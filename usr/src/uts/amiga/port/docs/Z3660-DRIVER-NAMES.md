# The Z3660's drivers under their own names (profile a3000-z3660-528m rev 3)

Up to rev 1 the A3000 + Z3660 kit kernel drove the Z3660's RTG with the MNT
ZZ9000 driver built for the Z3660 rows (kit `zz9000-z3660`, `/dev/zz9000`,
major 49, lines "zz9000:"). A machine with a Z3660 and a ZZ9000 could not
have both (plan row 0.9: "z3660 should have its own name ... people may have
more than 1 graphics card"). Rev 3 links the Z3660's own drivers and nothing
else: on a Z3660 the RTG is `/dev/z3660rtg` (major 55) and every program
opens it there; `/dev/zz9000` (major 49) is the MNT ZZ9000's alone. (Rev 2,
`83a0c6c`, also bound major 49 to the z3660rtg driver as a transition; that
alias is gone.)

## Names

| | ZZ9000 (MNT card) | Z3660 RTG | Z3660 Ethernet |
|---|---|---|---|
| source | `io/zz9000` | `io/z3660rtg` (amix-z3660rtg 1.0 + patches; 0001-0008 = `io/zz9000`'s, checked byte for byte; 0009 = Z3660 rows only, own names) | `io/z3660net` (amix-z3660net, unchanged) |
| kernel symbols | `zz9000*` | `z3660rtg*` (`z3660rtgvtinfo/vtpan/vtdirty`, `z3660rtg_blit_on`) | `z3660eth*` (upstream's; `S97zenintr` writes `z3660eth_intr`) |
| messages | `zz9000:` | `z3660rtg:`; nothing without the board (fixed window `bprobe()`d) | `zen:` (the interface); nothing without the board |
| node | `/dev/zz9000` c 49 0 | `/dev/z3660rtg` c 55 0 | `/dev/zen0` c 51, interface `zen0` (unchanged) |
| X card (`/etc/X11/amix-card`) | `zz9000` | `z3660` | - |
| kits | `zz9000` (unchanged), `zz9000-z3660` (rev 1 only) | `z3660rtg` (5x7 console glyphs, shippable), `z3660rtg-font` (Commodore's console font, host-made) | `z3660net`, `z3660net-int6` (were `z3660eth`, `z3660eth-int6` up to 0.1) |

`z3660eth-int6` was already the Z3660's own Ethernet driver (Jussi
Alanärä's z3660eth, the Z3660's MAC behind AutoConfig 0x144B0001, INT6
receive); only the kit got the driver's name. Its image bytes do not change.

## Rev 3 kits, in chain order

`z3660scsi` 0.1, `z3660rtg-font` 0.2, `z3660net-int6` 0.2,
`vt040-z3660rtg` 0.1, `audio` 0.1, `paula` 0.1, `random` 0.1.

- `z3660rtg-font`: the z3660rtg driver with the console's font (`sunfont.o`,
  `commodore=`), the flags of rev 1's RTG (`ZZ9K_KVMAP`, `ZZ9K_FB_NC`,
  `ZZ9K_MAP_BOARD`); `conflicts=zz9k_regoff_z3660 z3660rtginit`: never with
  `zz9000-z3660`, the z3660 variant's built-in driver or a second z3660rtg.
  It links next to the plain `zz9000` kit (a ZZ9000 and a Z3660 in one
  machine: two drivers, two nodes).
- `vt040-z3660rtg`: `vt040.c` compiled with the hooks mapped to
  `z3660rtgvt*` (`make-kit-040.sh --rtg z3660rtg`); the console card is a
  build-time choice until plan row 0.9 (2) picks it at boot.

`kernel-compare.py` learnt `rename OLD NEW` (allow file): rev 3 is compared
with m6-msp with `z3660rtg*` read as `zz9000*`; every function of the
renamed driver is identical except patch 0009's, and `cdevsw[49]` is now
`nodev` (allow file, rev 2/3 block).

## Userland

Every program finds its RTG through one lookup, amix-userland
`library/rtgdev` (`<amix/rtgdev.h>`): the boards present, from the nodes
`/dev/z3660rtg` and `/dev/zz9000` and the driver's `RTGIOC_GETCAPS` board
name, each with its type, node and X card name; programs for the Z3660's
core 1 ask for the Z3660 alone. No program names a node itself. The type
comes from the driver's answer, not from the node: m6-msp's built-in zz9000
driver with the Z3660 rows (older than GETCAPS) answers ZZ9KIOC_GETINFO with
the Z3660's product on `/dev/zz9000`, so the same userland still works after
a fall back to m6-msp.

Ported (amix-userland, 2026-12-04): z3660-tools 2 (armbench, zzglstat,
ovloff, hdmioff, `S98z3660core`, silent without a Z3660), rtg-tools 1 (the
zz9k tools and `S99zz9000`, the console on the first board: until then
installed by hand), c1uae (uae4arm), c1q3 (ioquake3), libmikmod's
drv_hdmi, ffmpeg (vplay, zzav, zzmpeg, libs3d), SDL2 (zzhdmi, zz9k),
TinyGL, soft3d, OpenSSL's zzc offload, Mesa 3.1's s3d, libamixstat 1.7,
AmixCast, amixdisplay/setlogin, `Xamix-dt` (cde-dtlogin 1.0.10: `-card`
from `rtgls -c` without `/etc/X11/amix-card`), amix-hw (amix-pkg 0.5.8),
the AMIX Installer 0.9.7; amix-gate's core 1 tools, libzzgl and zz9k
tools.  Xamix's own probe already does what rtgdev does (card `z3660`:
`/dev/z3660rtg`, else a Z3660 behind `/dev/zz9000`; card `zz9000`: the MNT
ZZ9000 only) and is unchanged.

## On the box

`/dev/z3660rtg` (c 55 0, mode 666 as `/dev/zz9000` had) is made once by
hand with the kernel; `pkg` has no install actions.  `/dev/zz9000` stays
for m6-msp, which the same userland still drives (its zz9000 driver
answers GETINFO with the Z3660's product).  The hand-installed zz9k tools in `/usr/amiga/bin`
are superseded by rtg-tools' in `/usr/local/bin`.
