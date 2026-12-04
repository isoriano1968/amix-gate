# The Z3660's drivers under their own names (profile a3000-z3660-528m rev 2)

Up to rev 1 the A3000 + Z3660 kit kernel drove the Z3660's RTG with the MNT
ZZ9000 driver built for the Z3660 rows (kit `zz9000-z3660`, `/dev/zz9000`,
major 49, lines "zz9000:"). A machine with a Z3660 and a ZZ9000 could not
have both (plan row 0.9: "z3660 should have its own name ... people may have
more than 1 graphics card"). Rev 2 links the Z3660's own drivers.

## Names

| | ZZ9000 (MNT card) | Z3660 RTG | Z3660 Ethernet |
|---|---|---|---|
| source | `io/zz9000` | `io/z3660rtg` (amix-z3660rtg 1.0 + patches; 0001-0008 = `io/zz9000`'s, checked byte for byte; 0009 = Z3660 rows only, own names) | `io/z3660net` (amix-z3660net, unchanged) |
| kernel symbols | `zz9000*` | `z3660rtg*` (`z3660rtgvtinfo/vtpan/vtdirty`, `z3660rtg_blit_on`) | `z3660eth*` (upstream's; `S97zenintr` writes `z3660eth_intr`) |
| messages | `zz9000:` | `z3660rtg:`; nothing without the board (fixed window `bprobe()`d) | `zen:` (the interface); nothing without the board |
| node | `/dev/zz9000` c 49 | `/dev/z3660rtg` c 55 (+ `/dev/zz9000` c 49 through `z3660rtg-compat49`) | `/dev/zen0` c 51, interface `zen0` (unchanged) |
| X card (`/etc/X11/amix-card`) | `zz9000` | `z3660` | - |
| kits | `zz9000`, `zz9000-z3660` (rev 1) | `z3660rtg` (5x7 console glyphs, shippable), `z3660rtg-font` (Commodore's console font, host-made), `z3660rtg-compat49` | `z3660net`, `z3660net-int6` (were `z3660eth`, `z3660eth-int6` up to 0.1) |

`z3660eth-int6` was already the Z3660's own Ethernet driver (Jussi
Alanärä's z3660eth, the Z3660's MAC behind AutoConfig 0x144B0001, INT6
receive); only the kit got the driver's name. Its image bytes do not change.

## Rev 2 kits, in chain order

`z3660scsi` 0.1, `z3660rtg-font` 0.2, `z3660rtg-compat49` 0.2,
`z3660net-int6` 0.2, `vt040-z3660rtg` 0.1, `audio` 0.1, `paula` 0.1,
`random` 0.1.

- `z3660rtg-font`: the z3660rtg driver with the console's font (`sunfont.o`,
  `commodore=`), the flags of rev 1's RTG (`ZZ9K_KVMAP`, `ZZ9K_FB_NC`,
  `ZZ9K_MAP_BOARD`); `conflicts=zz9k_regoff_z3660 z3660rtginit`: never with
  `zz9000-z3660`, the z3660 variant's built-in driver or a second z3660rtg.
  It links next to the plain `zz9000` kit (a ZZ9000 and a Z3660 in one
  machine: two drivers, two nodes).
- `z3660rtg-compat49`: no object; binds `cdevsw[49]` to the z3660rtg entry
  points as well, so `/dev/zz9000` (c 49 0, as on the box) reaches the
  Z3660 RTG from both kernels (m6-msp and rev 2) while userland moves to
  `/dev/z3660rtg`. Requires the z3660rtg driver, refused next to any zz9000
  driver (slot 49 must be `nodev`). Drop it from the profile once nothing
  opens `/dev/zz9000` for the Z3660 (list below).
- `vt040-z3660rtg`: `vt040.c` compiled with the hooks mapped to
  `z3660rtgvt*` (`make-kit-040.sh --rtg z3660rtg`); the console card is a
  build-time choice until plan row 0.9 (2) picks it at boot.

`kernel-compare.py` learnt `rename OLD NEW` (allow file): rev 2 is compared
with m6-msp with `z3660rtg*` read as `zz9000*`; every function of the
renamed driver is identical except patch 0009's (allow file, rev 2 block).

## Userland that opens /dev/zz9000 (works through compat49; must move)

Already Z3660-aware (open `/dev/z3660rtg` first, `/dev/zz9000` as the
fallback): Xamix (`x11/xserver-amix` `local-rtg-z3660.patch`, card `z3660`;
card `zz9000` refuses a Z3660), `amix-pkg` `hw.c`, the AMIX Installer
(`netinstall.py` `X_CARD`, `kernel.py`/`plan.py` z3660rtg).

Hard-coded `/dev/zz9000`, to take `/dev/z3660rtg` first (or `-d`):
`io/zz9000` tools and `S99zz9000` (`zz9k_test`, `zz9k_mode`, `zz9k_modes`,
`ztop`, `zz9k_monsw`, `zz9k_cat`, `zz9k_reg` ...; amix-userland
`sysutils/z3660-tools`), `library/soft3d` (libs3d, soft3dtest),
`multimedia/ffmpeg` (vplay, zzav, zzmpeg, libs3d), `library/sdl2` (zzhdmi,
zz9k render), `library/tinygl` (zsoft3d), `x11/mesa-31` (patch 0001),
`audio/libmikmod` (drv_hdmi), `library/openssl` (zzc offload),
`library/amixstat`, `desktop/cde-apps` (amixdisplay + setlogin, amixcast,
amixuae, amixq3), `emulators/uae4arm` (c1uae), `games/ioquake3` (c1q3),
`tools/net/hdmioff.c`.

Kit ids to follow in amix-userland: `components/driver/z3660eth-int6` ->
`driver/z3660net-int6` (`KIT_ID`), `system/kernel-a3000-z3660-528m`
(manifest `require driver/z3660net-int6`, `driver/vt040-z3660rtg`; the
z3660rtg-font kit is host-made like zz9000-z3660 was; `z3660rtg-compat49` is
shippable), the AMIX Installer's `kernel.py` driver table (`z3660eth*` ->
`z3660net*`, the new z3660rtg forms, `vt040-z3660rtg`) and its tests.

## On the box

`/dev/z3660rtg` does not exist yet: `mknod /dev/z3660rtg c 55 0` (mode and
owner as `/dev/zz9000`). Under m6-msp major 55 is `nodev` (the open fails);
`/dev/zz9000` stays c 49 0 and works under both kernels.
