#!/bin/sh
# make-kit-040.sh [OUTDIR] -- the AMIX Installer's paula kit for the
# 68040/68060 PORT kernels (Model B, 4 KB pages): /dev/paula (major 53), one
# program drives Paula's four channels register by register, replayed from
# CIA-A timer B (src/paula.c says why and how; the relink-040-paula.sh stage
# of the A3000 + Z3660 kernel).  OUTDIR defaults to kit-040/ beside this
# script (gitignored).
#
#   paula_040.o             src/paula.c, -m68040 against the Model-B headers
#   paula_pad.o             pads the kernel's .data back to a multiple of 4
#   patch_paula_cdevsw.py   cdevsw[53] d_open/d_close/d_ioctl (asserting nodev)
#   kit_override.py         the base step of overrides= (port/src): weakens
#                           the replaced symbols (keeps=: *_stock names)
#   patch_io_init.py        (unused by this kit: no init; for the chain of the
#                           kits linked with it, as in every kit)
#   check_relink_relocs.py  the loader's relocation check
#   LICENSE.paula, KIT.info (line=040), KIT.sha256
#
# overrides=aciaaintr: paula.o's level-2 CIA-A handler does the stock
# keyboard / parallel / clock work and then timer B; kit-relink.sh weakens
# the base's, so int2_tbl[0] binds to it.  requires=paula_busy audio_nopen:
# the audio kit (its /dev/audio exclusion); link paula after it.
#
# Kernel code is compiled with the gcc 2.7.2.3 cross compiler only.  Needs
# AMIX_ROOT (or a port config.sh) with usr/sys/amiga/inc (memory.h,
# amigahr.h), and m68k-cbm-sysv4-gcc on PATH.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
PORT=$(cd "$HERE/../../../port" && pwd)
. "$PORT/tools/kit-lib.sh"
kit_env
OUT=${1:-$HERE/kit-040}
VERSION=0.1
A=$AMIX_ROOT/usr/sys/amiga
[ -f "$A/inc/memory.h" ] || { echo "AMIX_ROOT has no usr/sys/amiga/inc/memory.h" >&2; exit 1; }

B="$HERE/build/paulakit040"; rm -rf "$B"; mkdir -p "$B/src"
cp "$HERE/src/paula.c" "$HERE/src/paula.h" "$B/src/"
# the Amiga memory.h (AllocMem), not libc's <memory.h> that the -I order would find first
cp "$A/inc/memory.h" "$B/src/"
kit_modelb_sysroot "$B"
(cd "$B/src" && AMIX_SYSROOT="$KIT_SYSROOT" m68k-cbm-sysv4-gcc $KIT_CF040 -Dsigned=__signed__ \
	-I. -I"$A/inc" -c paula.c -o "$B/paula_040.o")
kit_check_040 "$B/paula_040.o"
SR=$($OBJDUMP -d "$B/paula_040.o" | grep -cE ',%sr$' || true)
[ "$SR" -gt 0 ] || { echo "[FAIL] paula_040.o writes %sr nowhere: spl4()/splx() lost"; exit 1; }
D=$($NM "$B/paula_040.o" | awk 'NF==3 && $2 ~ /^[A-Z]$/ {print $3}' | LC_ALL=C sort | tr '\n' ' ')
echo "[OK] defines $D; $SR SR writes"
kit_pad "$B/paula_040.o" "$B/paula_pad.o"

rm -rf "$OUT"; mkdir -p "$OUT"
cp "$B/paula_040.o" "$B/paula_pad.o" "$HERE/src/patch_paula_cdevsw.py" "$KIT_IOINIT" "$KIT_RELOCS" "$KIT_OVERRIDE" "$OUT/"
cp "$HERE/../LICENSE" "$OUT/LICENSE.paula"
kit_info "$OUT" id=paula version=$VERSION major=53 node=/dev/paula line=040 init= intr= \
	"entries=paulaopen paulaclose paulaioctl" overrides=aciaaintr \
	"requires=paula_busy audio_nopen kbintr parintr clock_int addupc_clk displaytype AllocMem FreeMem" \
	streams=no
kit_sums "$OUT" paula_040.o paula_pad.o patch_paula_cdevsw.py patch_io_init.py kit_override.py check_relink_relocs.py \
	LICENSE.paula KIT.info
rm -rf "$B"
echo "[OK] paula kit $VERSION (040) in $OUT"
cat "$OUT/KIT.info" "$OUT/KIT.sha256"
