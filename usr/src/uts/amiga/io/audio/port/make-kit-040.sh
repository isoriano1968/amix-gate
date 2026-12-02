#!/bin/sh
# make-kit-040.sh [OUTDIR] -- the AMIX Installer's audio kit for the
# 68040/68060 PORT kernels (Model B, 4 KB pages): the stock Amiga audio
# driver (/dev/audio, major 46) with the fixes of the A3000 + Z3660 kernel
# (the relink-040-audio.sh stage): ISSUE-68 (closing the device with sound in
# flight panicked in audiointr), the double ioctl ACK, sample-locked stereo,
# and the /dev/paula exclusion (paula_busy, audio_nopen: the paula kit needs
# them).  OUTDIR defaults to kit-040/ beside this script (gitignored).
#
#   audio_040.o             $AMIX_ROOT/usr/sys/amiga/driver/audio.c and
#                           audio.h, patched at kit build time by
#                           port/src/patch_audio_close.py,
#                           port/src/patch_audio_stereo.py and
#                           io/paula/port/src/patch_audio_paula.py, compiled
#                           -m68040 against the Model-B headers
#   audio_pad.o             pads the kernel's .data back to a multiple of 4
#   kit_override.py         the base step of overrides= (port/src): weakens
#                           the replaced symbols (keeps=: *_stock names)
#   patch_io_init.py        (unused by this kit: no init; for the chain of the
#                           kits linked with it, as in every kit)
#   check_relink_relocs.py  the loader's relocation check
#   KIT.info (line=040), KIT.sha256
#
# Commodore's driver: the kit is made on the user's host from the user's own
# usr/sys and never shipped prebuilt (KIT.info commodore=).
# overrides=audioinfo audioinit audiointr: kit-relink.sh weakens the stock
# driver's three global entry points, so cdevsw[46] (audioinfo), the start-up
# call (audioinit) and the level-4 interrupt (audiointr) bind to the new
# object; the stock body stays as dead code (as in relink-040-audio.sh).
#
# Kernel code is compiled with the gcc 2.7.2.3 cross compiler only.  Needs
# AMIX_ROOT (or a port config.sh) with usr/sys/amiga/driver/audio.[ch] and
# usr/sys/amiga/inc/memory.h, and m68k-cbm-sysv4-gcc on PATH.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
PORT=$(cd "$HERE/../../../port" && pwd)
PSRC=$(cd "$HERE/../../paula/port/src" && pwd)
. "$PORT/tools/kit-lib.sh"
kit_env
OUT=${1:-$HERE/kit-040}
VERSION=0.1
A=$AMIX_ROOT/usr/sys/amiga
for f in driver/audio.c driver/audio.h inc/memory.h; do
	[ -f "$A/$f" ] || { echo "AMIX_ROOT has no usr/sys/amiga/$f" >&2; exit 1; }
done

B="$HERE/build/audiokit040"; rm -rf "$B"; mkdir -p "$B/src"
cp "$A/driver/audio.c" "$A/driver/audio.h" "$B/src/"
# the Amiga memory.h, not libc's <memory.h> that the -I order would find first
cp "$A/inc/memory.h" "$B/src/"
python3 "$PORT/src/patch_audio_close.py" "$B/src/audio.c"
python3 "$PORT/src/patch_audio_stereo.py" "$B/src/audio.c" "$B/src/audio.h"
python3 "$PSRC/patch_audio_paula.py" "$B/src/audio.c"
kit_modelb_sysroot "$B"
# -traditional knows no "signed"; audio.h and audiohw.h use "signed char"
(cd "$B/src" && AMIX_SYSROOT="$KIT_SYSROOT" m68k-cbm-sysv4-gcc $KIT_CF040 -Dsigned=__signed__ \
	-I. -I"$A/inc" -c audio.c -o "$B/audio_040.o")
kit_check_040 "$B/audio_040.o"
SR=$($OBJDUMP -d "$B/audio_040.o" | grep -cE ',%sr$' || true)
[ "$SR" -gt 0 ] || { echo "[FAIL] audio_040.o writes %sr nowhere: spl()/splx() lost"; exit 1; }
D=$($NM "$B/audio_040.o" | awk 'NF==3 && $2 ~ /^[A-Z]$/ {print $3}' | LC_ALL=C sort | tr '\n' ' ')
for s in audioinfo audioinit audiointr paula_busy audio_nopen; do
	case " $D" in *" $s "*) ;; *) echo "[FAIL] audio_040.o does not define $s ($D)"; exit 1 ;; esac
done
echo "[OK] defines $D; $SR SR writes"
kit_pad "$B/audio_040.o" "$B/audio_pad.o"

rm -rf "$OUT"; mkdir -p "$OUT"
cp "$B/audio_040.o" "$B/audio_pad.o" "$KIT_IOINIT" "$KIT_RELOCS" "$KIT_OVERRIDE" "$OUT/"
kit_info "$OUT" id=audio version=$VERSION major=46 node=/dev/audio line=040 init= intr= \
	"entries=paula_busy audio_nopen" "overrides=audioinfo audioinit audiointr" \
	commodore=audio_040.o streams=yes
kit_sums "$OUT" audio_040.o audio_pad.o patch_io_init.py kit_override.py check_relink_relocs.py KIT.info
rm -rf "$B"
echo "[OK] audio kit $VERSION (040) in $OUT"
cat "$OUT/KIT.info" "$OUT/KIT.sha256"
