#!/bin/sh
# make-kit-040.sh [--rtg z3660rtg] [OUTDIR] -- the AMIX Installer's vt040 kit for the
# 68040/68060 PORT kernels (Model B, 4 KB pages): virtual terminals on the
# RTG (port/src/vt040.c, the relink-040-vt.sh stage of the A3000 + Z3660
# kernel).  Alt+F1..F10 and Alt+Esc switch between the stock text consoles,
# mirrored onto the RTG output, and an X session on the RTG, both ways.
# OUTDIR defaults to kit-040/ beside this script (gitignored).
#
#   vt040.o                 port/src/vt040.c, -m68040 against the Model-B
#                           headers and the console's screen.h
#   vt_pad.o                pads the kernel's .data back to a multiple of 4
#   kit_override.py         the base step of overrides= (port/src): weakens
#                           the replaced symbols (keeps=: *_stock names)
#   patch_io_init.py        (unused by this kit: no init; for the chain of the
#                           kits linked with it, as in every kit)
#   check_relink_relocs.py  the loader's relocation check
#   KIT.info (line=040), KIT.sha256
#
# No device, no init, no interrupt.  vt040.o replaces three console routines
# of the base, DisplayScreen, SelectScreen and scrcon_put (KIT.info
# overrides=); kit-relink.sh weakens the base's and names their bodies
# *_stock (keeps=), which vt040.c calls for every screen with a bitmap.
# requires=: the RTG driver's VT hooks (zz9000vtinfo, zz9000vtpan,
# zz9000vtdirty), from the zz9000 or zz9000-z3660 kit; link vt040 after it.
# Nothing changes until the RTG console redirect is on (zz9000vtinfo fails
# before), so the kit is inert on a machine whose RTG never redirects.
#
#
# --rtg z3660rtg: the vt040-z3660rtg kit (OUTDIR default kit-040-z3660rtg/),
# the same vt040.c on the Z3660's own RTG driver: its hooks are named
# z3660rtgvtinfo, z3660rtgvtpan and z3660rtgvtdirty (io/z3660rtg, patch
# 0009), so vt040.c is compiled with the three names mapped (-D) and
# requires= them; link it after z3660rtg or z3660rtg-font.  The console card
# is chosen at build time for now; choosing it at boot is plan row 0.9 (2).
#
# Kernel code is compiled with the gcc 2.7.2.3 cross compiler only.  Needs
# AMIX_ROOT (or a port config.sh) with usr/sys/amiga/console, and
# m68k-cbm-sysv4-gcc on PATH, as the other kits.
set -e
RTG=zz9000
if [ "${1:-}" = --rtg ]; then
	case ${2:-} in z3660rtg) RTG=$2 ;; *) echo "--rtg takes z3660rtg (default: zz9000)" >&2; exit 2 ;; esac
	shift 2
fi
HERE=$(cd "$(dirname "$0")" && pwd)
PORT=$(cd "$HERE/../../../port" && pwd)
. "$PORT/tools/kit-lib.sh"
kit_env
if [ $RTG = zz9000 ]; then
	OUT=${1:-$HERE/kit-040}; ID=vt040; VERSION=0.1; VCF=
else
	OUT=${1:-$HERE/kit-040-$RTG}; ID=vt040-$RTG; VERSION=0.1
	VCF="-Dzz9000vtinfo=${RTG}vtinfo -Dzz9000vtpan=${RTG}vtpan -Dzz9000vtdirty=${RTG}vtdirty"
fi
[ -f "$AMIX_ROOT/usr/sys/amiga/console/screen.h" ] || {
	echo "AMIX_ROOT has no usr/sys/amiga/console/screen.h" >&2; exit 1; }

B="$HERE/build/vtkit040"; rm -rf "$B"; mkdir -p "$B/src"
cp "$PORT/src/vt040.c" "$B/src/"
kit_modelb_sysroot "$B"
(cd "$B/src" && AMIX_SYSROOT="$KIT_SYSROOT" m68k-cbm-sysv4-gcc $KIT_CF040 $VCF -I. \
	-I"$AMIX_ROOT/usr/sys/amiga/console" -I"$AMIX_ROOT/usr/sys/amiga/inc" \
	-c vt040.c -o "$B/vt040.o")
kit_check_040 "$B/vt040.o"
D=$($NM "$B/vt040.o" | awk 'NF==3 && $2 ~ /^[A-Z]$/ {print $3}' | LC_ALL=C sort | tr '\n' ' ')
[ "$D" = "DisplayScreen SelectScreen scrcon_put " ] || { echo "[FAIL] vt040.o defines: $D"; exit 1; }
U=$($NM "$B/vt040.o" | awk '$1=="U"{print $2}' | LC_ALL=C sort | tr '\n' ' ')
echo "[OK] defines $D; imports $U"
kit_pad "$B/vt040.o" "$B/vt_pad.o"

rm -rf "$OUT"; mkdir -p "$OUT"
cp "$B/vt040.o" "$B/vt_pad.o" "$KIT_IOINIT" "$KIT_RELOCS" "$KIT_OVERRIDE" "$OUT/"
U=" $U"
for h in vtinfo vtpan vtdirty; do
	case $U in *" $RTG$h "*) ;; *) echo "[FAIL] vt040.o does not import $RTG$h"; exit 1 ;; esac
done
kit_info "$OUT" id=$ID version=$VERSION major= node= line=040 init= intr= entries= \
	"overrides=DisplayScreen SelectScreen scrcon_put" "keeps=DisplayScreen SelectScreen scrcon_put" \
	"requires=${RTG}vtinfo ${RTG}vtpan ${RTG}vtdirty" conflicts=scrcon_put_stock streams=no
kit_sums "$OUT" vt040.o vt_pad.o patch_io_init.py kit_override.py check_relink_relocs.py KIT.info
rm -rf "$B"
echo "[OK] $ID kit $VERSION (040) in $OUT"
cat "$OUT/KIT.info" "$OUT/KIT.sha256"
