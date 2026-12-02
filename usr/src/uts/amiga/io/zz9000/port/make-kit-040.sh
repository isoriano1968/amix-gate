#!/bin/sh
# make-kit-040.sh [--z3660] [OUTDIR] -- the AMIX Installer's zz9000 kit for the
# 68040/68060 PORT kernels (Model B, 4 KB pages): /dev/zz9000 (major 49) for
# the MNT ZZ9000 on Zorro II in an A3000/A4000 with a 68040/68060 card, so a
# generic-variant kernel (tools/amix-kernel-040) can have it.  OUTDIR defaults
# to kit-040/ beside this script (gitignored).
#
#   zz9000_040.o            overlay/usr/sys/amiga/driver/zz9000/zz9000.c
#                           compiled -m68040 against the Model-B headers with
#                            -DZZ9K_FB_NC: the framebuffer registered
#                             noncacheable-not-serialised (hat_cm_fb_add), so
#                             stores drain through the 68060 store buffer
#                             (as rtgfb-040 and the z3660 variant do);
#                            -DZZ9K_NO_BUILTINFONT: a kit carries no
#                             Commodore console font (the 5x7 glyphs draw the
#                             optional RTG console, as in the 030 kit)
#                           No ZZ9K_TARGET_*: the ZZ9000 rows only (Zorro II
#                           product 3; product 4 named and refused).  The
#                           Z3660's RTG has its own driver and kit
#                           (io/z3660rtg, /dev/z3660rtg, major 55).  No
#                           ZZ9K_KVMAP (a Zorro II board is in the identity
#                           map), no ZZ9K_MONSW, no ZZ9K_MAP_BOARD.
#   zz9000_pad.o            pads the kernel's .data back to a multiple of 4
#   patch_zz9000_cdevsw.py  cdevsw[49] d_open..d_mmap (asserting nodev)
#   patch_io_init.py        io_init[0] parinit -> amixdrv_init (port/src)
#   check_relink_relocs.py  the loader's relocation check
#   KIT.info (line=040), KIT.sha256
#
# The z3660 kernel variant has this driver built in (with the Z3660 rows):
# kit-relink.sh refuses the kit there (the base already has zz9000init).
#
# --z3660: the zz9000-z3660 kit (OUTDIR default kit-040-z3660/), the RTG
# driver of the A3000 + Z3660 kernel as a kit: /dev/zz9000 (major 49) with
# the Z3660 rows, for a generic-variant base, exactly the flags of the z3660
# variant's built-in driver (relink-040-zz9000kv.sh, chain-z3660-a3000.sh):
#   zz9000_040.o            -DZZ9K_TARGET_Z3660 (the Z3660 rows: autoconfig
#                           at 0x50000000, product 4), -DZZ9K_KVMAP (the
#                           board above VSECT1 through dev_kvmap),
#                           -DZZ9K_FB_NC, -DZZ9K_MAP_BOARD (soft3D maps the
#                           whole board); with the console's font
#   devkvmap040.o           port/src/devkvmap040.s, provides=dev_kvmap
#                           dev_kvunmap (left out when the base or an earlier
#                           kit has them: the va2000/rtgfb kits)
#   sunfont.o               builtinfont[] for the RTG text console: made at
#                           kit build time from $AMIX_ROOT/usr/sys/amiga/
#                           console/sunfont.s (tools/sunfont-gas.py), as
#                           tools/amix-kernel-040 does.  Commodore's font:
#                           this kit is made on the user's host from the
#                           user's usr/sys and never shipped prebuilt
#                           (KIT.info commodore=)
# conflicts=: the z3660rtg kit drives the same board (/dev/z3660rtg), the
# plain zz9000 kit has the same entry points; one RTG driver per kernel.
# zz9000init probes once at boot and is silent without a board.
# Kernel code is compiled with the gcc 2.7.2.3 cross compiler only.  Needs
# AMIX_ROOT (with usr/sys/amiga/console) and m68k-cbm-sysv4-gcc on PATH, as
# make-kit-030.sh.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
PORT=$(cd "$HERE/../../../port" && pwd)
SRC=$(cd "$HERE/../overlay/usr/sys/amiga/driver/zz9000" && pwd)
. "$PORT/tools/kit-lib.sh"
kit_env
Z3=0
[ "${1:-}" = --z3660 ] && { Z3=1; shift; }
if [ $Z3 = 1 ]; then OUT=${1:-$HERE/kit-040-z3660}; else OUT=${1:-$HERE/kit-040}; fi
VERSION=0.2
[ -f "$AMIX_ROOT/usr/sys/amiga/console/screen.h" ] || {
	echo "AMIX_ROOT has no usr/sys/amiga/console/screen.h" >&2; exit 1; }
# the RTG caps block in zz9000.h is io/rtgcaps.h's, byte for byte
sed -n '/^\/\* RTGCAPS BEGIN \*\/$/,/^\/\* RTGCAPS END \*\/$/p' "$HERE/../../rtgcaps.h" > "$HERE/.caps.a.$$"
sed -n '/^\/\* RTGCAPS BEGIN \*\/$/,/^\/\* RTGCAPS END \*\/$/p' "$SRC/zz9000.h" > "$HERE/.caps.b.$$"
if ! cmp -s "$HERE/.caps.a.$$" "$HERE/.caps.b.$$"; then
	rm -f "$HERE/.caps.a.$$" "$HERE/.caps.b.$$"
	echo "[FAIL] zz9000.h's RTGCAPS block differs from io/rtgcaps.h"; exit 1; fi
rm -f "$HERE/.caps.a.$$" "$HERE/.caps.b.$$"

B="$HERE/build/zz9000kit040"; rm -rf "$B"; mkdir -p "$B/amiga/driver/zz9000"
kit_modelb_sysroot "$B"
# zz9000.c includes ../../console/{screen,console}.h: the AMIX tree's layout
ln -s "$AMIX_ROOT/usr/sys/amiga/console" "$B/amiga/console"
cp "$SRC/zz9000.c" "$SRC/zz9000.h" "$B/amiga/driver/zz9000/"
if [ $Z3 = 1 ]; then
	ZCF="-DZZ9K_TARGET_Z3660 -DZZ9K_KVMAP -DZZ9K_FB_NC -DZZ9K_MAP_BOARD"
	WANT="autocon bootinfo builtinfont conputc copyin copyout dev_kvmap dev_kvunmap hat_cm_fb_add printf uiomove "
else
	ZCF="-DZZ9K_NO_BUILTINFONT -DZZ9K_FB_NC"
	WANT="autocon bootinfo conputc copyin copyout hat_cm_fb_add printf uiomove "
fi
(cd "$B/amiga/driver/zz9000" && AMIX_SYSROOT="$KIT_SYSROOT" m68k-cbm-sysv4-gcc $KIT_CF040 \
	-Dsigned=__signed__ $ZCF -I. -c zz9000.c -o "$B/zz9000_040.o")
kit_check_040 "$B/zz9000_040.o"
U=$($NM "$B/zz9000_040.o" | awk '$1=="U"{print $2}' | LC_ALL=C sort | tr '\n' ' ')
[ "$U" = "$WANT" ] || { echo "[FAIL] zz9000_040.o imports: $U"; exit 1; }
echo "[OK] imports: $U($ZCF took)"
G=$($NM "$B/zz9000_040.o" | awk 'NF==3 && $2 ~ /^[A-Z]$/ && $2 != "U" {print $3}' | LC_ALL=C sort | tr '\n' ' ')
echo "[*] globals: $G"
rm -rf "$OUT"; mkdir -p "$OUT"
if [ $Z3 = 1 ]; then
	$NM "$B/zz9000_040.o" | grep -qE " [dD] zz9k_regoff_z3660$" || { echo "[FAIL] no Z3660 rows"; exit 1; }
	m68k-cbm-sysv4-gcc -m68040 -c "$PORT/src/devkvmap040.s" -o "$B/devkvmap040.o"
	F="$AMIX_ROOT/usr/sys/amiga/console/sunfont.s"
	[ -f "$F" ] || { echo "[FAIL] no $F (the console font, from the user's usr/sys)"; exit 1; }
	python3 -I "$PORT/tools/sunfont-gas.py" "$F" "$B/sunfont.s"
	(cd "$B" && m68k-cbm-sysv4-as -o sunfont.o sunfont.s)
	D=$($NM "$B/sunfont.o" | awk 'NF==3 && $2 ~ /^[A-Z]$/ {print $3}' | tr '\n' ' ')
	[ "$D" = "builtinfont " ] || { echo "[FAIL] sunfont.o defines: $D"; exit 1; }
	kit_pad "$B/zz9000_040.o" "$B/devkvmap040.o" "$B/sunfont.o" "$B/zz9000_pad.o"
	cp "$B/zz9000_040.o" "$B/devkvmap040.o" "$B/sunfont.o" "$B/zz9000_pad.o" \
		"$HERE/src/patch_zz9000_cdevsw.py" "$KIT_IOINIT" "$KIT_RELOCS" "$OUT/"
	kit_info "$OUT" id=zz9000-z3660 version=$VERSION major=49 node=/dev/zz9000 line=040 init=zz9000init \
		"entries=zz9000init zz9000open zz9000close zz9000read zz9000write zz9000ioctl zz9000mmap zz9000vtinfo zz9000vtpan zz9000vtdirty" \
		"provides=dev_kvmap dev_kvunmap" "conflicts=z3660rtginit zz9000init" commodore=sunfont.o streams=no
	kit_sums "$OUT" zz9000_040.o devkvmap040.o sunfont.o zz9000_pad.o patch_zz9000_cdevsw.py \
		patch_io_init.py check_relink_relocs.py KIT.info
else
	kit_pad "$B/zz9000_040.o" "$B/zz9000_pad.o"
	cp "$B/zz9000_040.o" "$B/zz9000_pad.o" "$HERE/src/patch_zz9000_cdevsw.py" \
		"$KIT_IOINIT" "$KIT_RELOCS" "$OUT/"
	kit_info "$OUT" id=zz9000 version=$VERSION major=49 node=/dev/zz9000 line=040 init=zz9000init \
		"entries=zz9000init zz9000open zz9000close zz9000read zz9000write zz9000ioctl zz9000mmap" \
		streams=no
	kit_sums "$OUT" zz9000_040.o zz9000_pad.o patch_zz9000_cdevsw.py patch_io_init.py \
		check_relink_relocs.py KIT.info
fi
rm -rf "$B"
echo "[OK] $(sed -n 's/^id=//p' "$OUT/KIT.info") kit $VERSION (040) in $OUT"
cat "$OUT/KIT.info" "$OUT/KIT.sha256"
