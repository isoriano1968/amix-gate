#!/bin/sh
# make-kit-040.sh [OUTDIR] -- the AMIX Installer's random kit for the
# 68040/68060 PORT kernels (Model B, 4 KB pages): /dev/random and
# /dev/urandom (major 48, minors 0 and 1), the small non-blocking PRNG of
# src/random.c (the relink-040-random.sh stage of the A3000 + Z3660 kernel).
# OUTDIR defaults to kit-040/ beside this script (gitignored).
#
#   random_040.o            src/random.c, -m68040 against the Model-B headers
#   random_pad.o            pads the kernel's .data back to a multiple of 4
#   patch_random_cdevsw.py  cdevsw[48] d_open/d_close/d_read/d_write
#                           (asserting nodev)
#   patch_io_init.py        (unused by this kit: no init; for the chain of the
#                           kits linked with it, as in every kit)
#   check_relink_relocs.py  the loader's relocation check
#   LICENSE.random, KIT.info (line=040), KIT.sha256
#
# No init and no interrupt: the driver seeds itself at the first open.
# Kernel code is compiled with the gcc 2.7.2.3 cross compiler only.  Needs
# AMIX_ROOT (or a port config.sh) and m68k-cbm-sysv4-gcc on PATH.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
PORT=$(cd "$HERE/../../../port" && pwd)
. "$PORT/tools/kit-lib.sh"
kit_env
OUT=${1:-$HERE/kit-040}
VERSION=0.1

B="$HERE/build/randomkit040"; rm -rf "$B"; mkdir -p "$B/src"
cp "$HERE/src/random.c" "$B/src/"
kit_modelb_sysroot "$B"
(cd "$B/src" && AMIX_SYSROOT="$KIT_SYSROOT" m68k-cbm-sysv4-gcc $KIT_CF040 -Dsigned=__signed__ \
	-I. -I"$AMIX_ROOT/usr/sys/amiga/inc" -c random.c -o "$B/random_040.o")
kit_check_040 "$B/random_040.o"
D=$($NM "$B/random_040.o" | awk 'NF==3 && $2 ~ /^[A-Z]$/ {print $3}' | LC_ALL=C sort | tr '\n' ' ')
[ "$D" = "randclose randopen randread randwrite " ] || { echo "[FAIL] random_040.o defines: $D"; exit 1; }
kit_pad "$B/random_040.o" "$B/random_pad.o"

rm -rf "$OUT"; mkdir -p "$OUT"
cp "$B/random_040.o" "$B/random_pad.o" "$HERE/src/patch_random_cdevsw.py" "$KIT_IOINIT" "$KIT_RELOCS" "$OUT/"
cp "$HERE/../LICENSE" "$OUT/LICENSE.random"
kit_info "$OUT" id=random version=$VERSION major=48 "node=/dev/random /dev/urandom" line=040 init= intr= \
	"entries=randopen randclose randread randwrite" streams=no
kit_sums "$OUT" random_040.o random_pad.o patch_random_cdevsw.py patch_io_init.py check_relink_relocs.py \
	LICENSE.random KIT.info
rm -rf "$B"
echo "[OK] random kit $VERSION (040) in $OUT"
cat "$OUT/KIT.info" "$OUT/KIT.sha256"
