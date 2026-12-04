# The A3000 + Z3660 kernel from driver kits

Profile rev 3 replaces the RTG kit `zz9000-z3660` with the Z3660's own
`z3660rtg-font` (`/dev/z3660rtg`; no `/dev/zz9000` any more), `vt040` with
`vt040-z3660rtg`, and renames `z3660eth-int6` to `z3660net-int6`:
`Z3660-DRIVER-NAMES.md`. What follows describes rev 1.

The A3000 runs `m6-msp` (`68060-1108-0653`, sha256 `7e23e005...`), made by the
relink chain `tools/amix-kernel-040 --variant z3660` (see
`Z3660-A3000-KERNEL.md`). This document moves that kernel to the driver
model: a minimal base from `tools/amix-kernel-040 --variant generic`, plus
only the driver kits the machine needs, each made by its `make-kit-040.sh`
and linked by `tools/kit-relink.sh` (the way the AMIX Installer links kits).
The machine is described by the tracked profile
`profiles/a3000-z3660-528m.conf`; `tools/amix-kernel-profile` builds it from
one amix-gate commit.

## What m6-msp has, and where it comes from now

(a) belongs in the base (root disk, MMU/memory, CPU); (b) was already a kit;
(c) was only a relink stage or a hand step and is now a kit.

| Feature in m6-msp | Relink stage in m6-msp | Class | Now |
|---|---|---|---|
| 68040/68060 port kernel: Model B 4 KB pages, 040/060 MMU and caches, FPSP040/060, ISP060, `cputype`, the port's fixes | `relink-040.sh` | a | base |
| kvseg 32 MB (page array for 1 GB) | `relink-040-kvseg.sh` | a | base `--kvseg 32` |
| console mirrored on serial at the loader's speed | `relink-040-serkeep.sh` | a | base (default) |
| SysV shm, 16 MB segments | `relink-040-shm.sh` | a | base |
| 8 KB kseg table (the 256 MB panic fix) | `relink-040-ksegtbl.sh` | a | base |
| memory regions (`memregion`, `pfn_valid`) | `relink-040-memregions.sh` | a | base |
| memspan: one page array over every region, 528 MB with pvmk `z3reloc` | `relink-040-memspan.sh` | a | base |
| root `c8d0s1`, swap `c8d0s2` (Z3660 SCSI card 1 unit 0) | `tools/stamp-rootcard.py` | a | base `--root-card 1 --root-unit 0` |
| CACR `a0c08000` (060 store buffer + branch cache) | `tools/patch-kernel-cacr.py` | a | base `--cacr a0c08000` (new option) |
| swap size (`swapfile.nswap` 409600) | kept from the stock kernel | a | base (kept, or `--nswap`) |
| Z3660 SCSI, ZS-05, `dev_kvmap` above VSECT1, fourth `scsicard[]` row | `relink-040-z3660.sh` | b | kit `z3660scsi` |
| Z3660 Ethernet `zen0` (major 51), eth 1.0.0-7, `dev_kvmap` | `relink-040-z3660.sh` | b | kit `z3660eth` (polled) |
| `zen0` INT6 receive: `p6int` -> `z3660eth_p6`, `int2_tbl[4]` -> `z3660eth_p2` alone (no A2065 `aenintr`) | `relink-040-z3660.sh` `-DZ3660ETH_STATIC_INTR` + `relink-040-z3660intr.sh` `Z3660ETH_P2_ALONE=1` | c | kit `z3660eth-int6` (`make-kit-040.sh --int6`) |
| RTG `/dev/zz9000` (major 49) with the Z3660 rows, `ZZ9K_KVMAP`, `ZZ9K_FB_NC`, soft3D `ZZ9K_MAP_BOARD`, the console font, `dev_kvmap` | `relink-040-zz9000kv.sh` | c | kit `zz9000-z3660` (`make-kit-040.sh --z3660`) |
| virtual terminals on the RTG (`vt040.c`: `DisplayScreen`, `SelectScreen`, `scrcon_put` replaced) | `relink-040-vt.sh` | c | kit `vt040` |
| fixed `/dev/audio` (major 46): ISSUE-68, double ACK, locked stereo, paula exclusion | `relink-040-audio.sh` | c | kit `audio` |
| `/dev/paula` (major 53), CIA-A timer B in `aciaaintr` | `relink-040-paula.sh` | c | kit `paula` |
| `/dev/random`, `/dev/urandom` (major 48) | `relink-040-random.sh` | c | kit `random` |
| dd.c ordering island `dd_startio_first` (linked, never wired) | `z3660_glue040.s` | - | dropped: dead code in m6-msp |
| `parinit` wrappers (`zz9000init`, the runtime `cdevsw[51].d_str` store) | `parinit_zz9000.s`, `z3660_glue040.s` | - | replaced by `amixdrv_init` and the static `cdevsw[51]` patch |

Not in m6-msp and not in the profile: the RTG console hook `c1hook` (vt040
replaced it), the Hydra driver (z3660-max-performance), `/dev/z3660rtg`
(the other Z3660 RTG kit, refused next to `zz9000-z3660`).

## The base

```sh
sh tools/amix-kernel-040 --variant generic --kvseg 32 --root-card 1 --root-unit 0 \
  --cacr a0c08000 --netbsd syssrc-10.1.tgz /path/to/stock/stand/unix base
```

It has no driver for a board the A3000 lacks beyond the stock 2.1c ones
(the stock A2065 `aeninfo` is still in `cdevsw[18]`, uncalled at level 2 once
`z3660eth-int6` is linked: plan C.4 removes it).

## The kits, in chain order

| Kit | Major / node | init | Level 2/6 | Replaces in the base | Needs |
|---|---|---|---|---|---|
| `z3660scsi` 0.1 | dd 18/40 | - | - | `scsicard[]` (lea retarget) | - |
| `z3660eth-int6` 0.1 | 51 `/dev/zen0` | - | p6int, int2_tbl[4] | - | `p6int`, `int2_tbl` |
| `zz9000-z3660` 0.2 | 49 `/dev/zz9000` | `zz9000init` | - | - | - |
| `vt040` 0.1 | - | - | - | `DisplayScreen`, `SelectScreen`, `scrcon_put` (kept as `*_stock`) | `zz9000vt*` |
| `audio` 0.1 | 46 `/dev/audio` | - | - | `audioinfo`, `audioinit`, `audiointr` | - |
| `paula` 0.1 | 53 `/dev/paula` | - | - | `aciaaintr` | `paula_busy`, `audio_nopen` |
| `random` 0.1 | 48 `/dev/random` | - | - | - | - |

`kit-relink.sh` learnt the keys these kits need (KIT.info):
`overrides=` (base globals the kit replaces: weakened on a private copy of
the base, so every reference binds to the kit), `keeps=` (those whose base
body stays callable as `<sym>_stock`), `requires=` (symbols the base or an
earlier kit must define). `conflicts=` now also refuses a kit when an
earlier kit's objects have the symbol: `z3660eth` and `z3660eth-int6`,
`zz9000-z3660` and `z3660rtg` or `zz9000` never link together, in either
order; a symbol two kits override is refused. Kits without these keys link
byte for byte as before. The base step of `overrides=`/`keeps=` is
`src/kit_override.py` (shipped in the vt040, audio and paula kits), which
the AMIX Installer runs too: from amix-installer 0.9.5 on, its `kernel.py`
links the same image as `kit-relink.sh` (24 kit combinations on a generic
and on the profile's base byte-identical, 7 refused combinations refused by
both; kits in the installer's order: storage, graphics, network, the rest).

`zz9000-z3660` (the console font) and `audio` (Commodore's `audio.c`)
contain objects made from the user's own `usr/sys`: `KIT.info commodore=`
names them. These kits are built on the user's host, never shipped prebuilt.

## Build from a pinned commit

```sh
sh tools/amix-kernel-profile --profile a3000-z3660-528m --commit <rev> \
  --amix-root /path/to/amix-root --netbsd syssrc-10.1.tgz \
  --ref /path/to/m6-msp /path/to/stock/stand/unix unix.a3000
```

The tree comes from `git archive <rev>`, never from the working tree. The
build id is `68040-g<8 hex of the commit>`. `unix.a3000.manifest` records
the commit, the profile's sha256, the compilers, the base's `.info`, each
kit's version and `KIT.sha256` digest, the comparison result and the
kernel's sha256: what a kernel package installs as `/stand/unix.manifest`.
Two runs give the same image byte for byte.

## Compared with m6-msp

`tools/kernel-compare.py` compares by name, not address: every function and
data object (size, bytes with relocated fields masked, relocations by target
name; branches `ld -r` resolved compared by target too), the device
switches per major, the boot, level-2 and level-6 chains, and the stamps.
`profiles/a3000-z3660-528m.allow` lists what may differ.

From commit `e2c19ee`, base 2.1p2a (`c3feede0...`): build id
`68040-ge2c19eea`, 1959823 bytes, sha256 `d7885321...`. Against m6-msp:

| | m6-msp | kit kernel |
|---|---|---|
| rootdev / swap | `00480018` / `c8d0s2` | same |
| CACR | `a0c08000` | same |
| `.text` / `.data` / `.bss` | `0x101ace` / `0x1d448` / `0x3b5dc` | `0x101f48` / `0x1d418` / `0x3b5dc` |
| majors bound | 46 audio, 48 random, 49 zz9000, 51 zen0, 53 paula (+ stock) | the same entry points |
| `int2_tbl` | aciaaintr jbintr a2091intr a3091intr_demux `z3660eth_p2` (next `z3660eth_none`) | same |
| `p6int` | `z3660eth_p6` (next `aciabintr`) | same |
| `io_init[0]` | `parinit` wrapper: `zz9000init`, `cdevsw[51].d_str` store, stock `parinit` | `amixdrv_init`: stock `parinit`, `zz9000init` |
| memory (kvseg, shm, ksegtbl, memregion, memspan) | | every function and object identical |

Every other function and data object (4521 by name) is identical. The
differences, all in the allow list:

- the kit mechanism: `io_init[0]` (above); `cdevsw[51]` gets `d_str =
  z3660ethinfo` in the image (its `d_xhalt` nodev relocation moved there,
  `patch_z3660eth_cdevsw.py`) where m6-msp stores it at boot; the SCSI and
  Ethernet kits call privately named `z3660scsi_kvmap`/`z3660eth_kvmap`
  copies of `dev_kvmap` (the RTG kit brings `dev_kvmap` itself);
  `dd_startio_first`, `parinit_orig`, `parinit_z3660` are gone, `startio`
  stays local;
- the driver commits since 2026-11-08 (as in `Z3660-A3000-KERNEL.md`):
  z3660net patch 0006 (`z3660eth_absent`, `z3660eth_map` and the functions
  whose string offsets moved), the silent zz9000 probe, `RTGIOC_GETCAPS`
  and the colour modes per board row (`zz9k_*`, `zz9000*`).

Against the z3660 variant of the same driver sources (`4baca894...`, the
gate kernel of plan C.2, rebuilt unchanged after these commits with
`--buildid k6e56575b`) only the first group differs: the drivers are the
same objects.

## FS-UAE

FS-UAE (A3000, 68060, `test-tools/fsuae/amixemu.py` through pvmk, root
restamped to `c6d0` with `restamp-root.py`) has no Z3660: the SCSI, Ethernet
and RTG kits can only show that they stay quiet. Nothing here is a Z3660
result. 2026-12-02, `68040-ge2c19eea`:

- boots to the multi-user login in the 16 + 128 + 128 MB layout (memregion
  0-3 as on m6-msp, "in the page array (memspan)"); FS-UAE refuses 256 MB
  of CPU-slot RAM, so the full 528 MB layout cannot be emulated;
- no kernel line from the absent boards; `S97zenintr` sets INT6 (the
  `z3660eth_intr` symbol of the kit); the rc scripts' own zz9000/slink
  messages are userland;
- the device nodes, from a guest script started by the test hook
  (`68040-ge2c19eea`): `/dev/urandom` and `/dev/random` (48) read, a write
  to `/dev/urandom` and 256 KB of reads pass; `/dev/paula` (53) opens, a
  second open is refused while it is open, `/dev/audio` (46) is refused
  while `/dev/paula` is open and opens before and after (the exclusion);
  `/dev/zen0` (51) refuses the open without a board; `/dev/zz9000` (49)
  opens without a board, as the same driver in m6-msp does (the open does
  not probe; its ioctls do). Then `shutdown -i0` halts cleanly.

The earlier stalls had one cause: the stock audio driver's first open
(`audio.c`, the channel set-up) busy-waits for each channel's DMA-done bit
in INTREQR with no timeout (Commodore's own `<IMPLEMENT>` note), and FS-UAE
run with `--uae_sound_output=none` (amixemu.py's default) never sets it, so
the kernel spins at the open and everything stops. The z3660-variant
kernel stops the same way with the same script; the log lines that seemed
to stop at `/dev/random` were only not flushed yet (the console shows the
stop at the `/dev/audio` open). Audio tests in FS-UAE need
`--uae=--uae_sound_output=interrupts`; a real A3000 always sets the bit.

## Packages: kits installed, kernel relinked

What goes where, so that a kit package changes the kernel without anything
Commodore's being shipped and without touching `/stand/unix` or pvmk:

| Piece | Where | From |
|---|---|---|
| machine profile | `/etc/amix/kernel/profile.conf` | package `system/kernel-a3000-z3660-528m` (amix-userland), = `profiles/a3000-z3660-528m.conf` of a pinned commit; requires the shippable kits |
| shippable kits | `/usr/lib/amix/kits/040/<id>/` | one package each, `driver/<id>`: z3660scsi, z3660eth-int6, vt040, paula, random (`make-rules/kernelkit.mk`: the kit's `make-kit-040.sh` from a pinned commit, `git archive`) |
| Commodore-derived kits | `/var/amix/kits/040/<id>/` | made on the user's host from the user's `usr/sys` (zz9000-z3660: the console font; audio: `audio.c`), never packaged (`KIT.info commodore=`; `kernelkit.mk` refuses them) |
| kernel base | `/stand/unix.base`, `.info` | made once on the user's host by `amix-kernel-040` with the profile's `base.*` options from the user's stock kernel, never packaged |
| new kernel | `/stand/unix.new`, `/stand/unix.new.manifest` | `tools/amix-kernel-relink` |
| running kernel | `/stand/unix` (m6-msp), the pvmk default | untouched until `amix-kernel-relink promote` |

`amix-kernel-relink [-R ROOT] relink` checks the profile, the base's `.info`
against the profile's base options, every kit against its `KIT.sha256`, then
links with `kit-relink.sh` and writes `unix.new` and its manifest (profile and
base hashes, each kit's version and `KIT.sha256` digest, host-made kits
marked, the image's sha256) as `.tmp`, checked, renamed. `status` shows what
is installed; `promote` (after `unix.new` has booted and been checked) makes
it `/stand/unix`, keeps the old one as `/stand/unix.prev`, and refuses a
`unix.new` that its manifest does not name.

The link needs GNU ld 2.8.1 (`m68k-cbm-sysv4-ld`), which AMIX does not have
natively, and `pkg` has no install actions: the relink runs on the host
against the image (`-R`), and on the box through the box lock (sync the
profile, base and kits down, relink, put `unix.new` and its manifest up as
`.new`, sha256, `mv`). A native binutils 2.8.1 for AMIX would let it run on
the box after `pkg install`.

pvmk is not changed. Its kernel chooser lists every kernel in `/stand` on
the AMIX roots, so `unix.new` is bootable at once (or `boot
UNIX_Root:/stand/unix.new` at its shell); the default entry stays
`/stand/unix`. A named second menu entry needs a new pvmk boot volume
(`mkadf` with the edited `pvmk.conf`, then `mkhdf ... pvbb` or `update
ser:` from the pvmk shell), the HD boot block form: a pvmk change of its
own, tested in FS-UAE first, not part of a kernel package.

Tested on the PC (2026-12-02): the five kit packages and the profile package
built from amix-gate `289cf93`, published to a scratch repository with
`amix-publish`, installed with the host build of `pkg` into an image root;
with the host-made base and the two host kits added, `amix-kernel-relink -R`
gave the image `kit-relink.sh` and the AMIX Installer give for the profile
(sha256 `634a0d90...`), `stand/unix` unchanged; a missing kit and a changed
kit file are refused; `promote` on a copy. That `unix.new` (root restamped
to `c6d0` for the emulator) boots in FS-UAE and passes the device-node
script above (with `--uae_sound_output=interrupts`), then halts cleanly.

## Before a box test

- Boot `unix.new` in FS-UAE from the chooser path, then on the box from
  pvmk's chooser, in the steps of `kernel-boot-step-by-step` (`-m #128`,
  256, then 528 MB), with the serial catcher armed; m6-msp stays the
  default.
- Publish the packages only from pushed commits (amix-gate pins).
