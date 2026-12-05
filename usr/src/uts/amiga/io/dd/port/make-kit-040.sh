#!/bin/sh
# make-kit-040.sh [OUTDIR] -- the AMIX Installer's dd kit for the 68040/68060
# PORT kernels (Model B, 4 KB pages): AMIX's own SCSI disk driver (dd.c, the
# dd disks of every controller: block major 18 / char major 40) and its
# partition module (sdpart.c), compiled from the user's usr/sys with the
# ISSUE-200 fixes.  OUTDIR defaults to kit-040/ beside this script
# (gitignored).
#
#   dd_040.o                $AMIX_ROOT/usr/sys/amiga/alien/dd.c, patched at
#                           kit build time by src/patch_dd_size.py (raw
#                           transfers past the end of a device move nothing,
#                           over it are cut there, counted in blocks)
#   sdpart_040.o            .../alien/sdpart.c, patched by
#                           src/patch_sdpart_size.py (slice 0, the whole
#                           unit, is sized by READ CAPACITY(10) at open
#                           instead of the fixed 1234567 blocks)
#   dd_pad.o                pads the kernel's .data back to a multiple of 4
#   kit_override.py         the base step of overrides= (port/src)
#   patch_io_init.py        (unused by this kit: no init; for the chain of the
#                           kits linked with it, as in every kit)
#   check_relink_relocs.py  the loader's relocation check
#   KIT.info (line=040), KIT.sha256
#
# overrides= every global definition of the two stock units, so the whole of
# dd.c and sdpart.c is the compiled source: one disk queue (ddtab), one
# partition table (partab).  The stock bodies stay as dead code.  The
# controllers (a3091, a2090, a2091, z3660) are untouched: they see the same
# sdcom requests.
#
# Commodore's driver: the kit is made on the user's host from the user's own
# usr/sys and never shipped prebuilt (KIT.info commodore=).
#
# Kernel code is compiled with the gcc 2.7.2.3 cross compiler only.  Needs
# AMIX_ROOT (or a port config.sh) with usr/sys/amiga/alien/{dd.c,sdpart.c,
# sd.h,rico.h,rdb.h}, and m68k-cbm-sysv4-gcc on PATH.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
PORT=$(cd "$HERE/../../../port" && pwd)
. "$PORT/tools/kit-lib.sh"
kit_env
OUT=${1:-$HERE/kit-040}
VERSION=0.1
A=$AMIX_ROOT/usr/sys/amiga/alien
for f in dd.c sdpart.c sd.h rico.h rdb.h; do
	[ -f "$A/$f" ] || { echo "AMIX_ROOT has no usr/sys/amiga/alien/$f" >&2; exit 1; }
done

B="$HERE/build/ddkit040"; rm -rf "$B"; mkdir -p "$B/src"
cp "$A/dd.c" "$A/sdpart.c" "$A/sd.h" "$A/rico.h" "$A/rdb.h" "$B/src/"
python3 "$HERE/src/patch_dd_size.py" "$B/src/dd.c"
python3 "$HERE/src/patch_sdpart_size.py" "$B/src/sdpart.c"
kit_modelb_sysroot "$B"
for u in dd sdpart; do
	(cd "$B/src" && AMIX_SYSROOT="$KIT_SYSROOT" m68k-cbm-sysv4-gcc $KIT_CF040 \
		-I. -c $u.c -o "$B/${u}_040.o")
	kit_check_040 "$B/${u}_040.o"
done
# the units define exactly the stock globals (the overrides), nothing more
want() {
	D=$($NM "$B/$1" | awk 'NF==3 && $2 ~ /^[A-Z]$/ && $2 != "U" {print $3}' | LC_ALL=C sort | tr '\n' ' ')
	[ "$D" = "$2" ] || { echo "[FAIL] $1 defines '$D', expected '$2'"; exit 1; }
	echo "[OK] $1 defines $D"
}
want dd_040.o "ddclose ddioctl ddopen ddprint ddread ddsize ddstrategy ddwrite "
want sdpart_040.o "sdblkno sddevsize sdpartition sdvalid "
for u in dd sdpart; do
	SR=$($OBJDUMP -d "$B/${u}_040.o" | grep -cE ',%sr$' || true)
	[ "$SR" -gt 0 ] || { echo "[FAIL] ${u}_040.o writes %sr nowhere: spl()/splx() lost"; exit 1; }
done
kit_pad "$B/dd_040.o" "$B/sdpart_040.o" "$B/dd_pad.o"

rm -rf "$OUT"; mkdir -p "$OUT"
cp "$B/dd_040.o" "$B/sdpart_040.o" "$B/dd_pad.o" "$KIT_IOINIT" "$KIT_RELOCS" "$KIT_OVERRIDE" "$OUT/"
kit_info "$OUT" id=dd version=$VERSION major= node= line=040 init= intr= \
	"overrides=ddopen ddclose ddread ddwrite ddioctl ddstrategy ddprint ddsize sdpartition sdvalid sdblkno sddevsize" \
	"commodore=dd_040.o sdpart_040.o"
kit_sums "$OUT" dd_040.o sdpart_040.o dd_pad.o patch_io_init.py kit_override.py check_relink_relocs.py KIT.info
rm -rf "$B"
echo "[OK] dd kit $VERSION (040) in $OUT"
cat "$OUT/KIT.info" "$OUT/KIT.sha256"
