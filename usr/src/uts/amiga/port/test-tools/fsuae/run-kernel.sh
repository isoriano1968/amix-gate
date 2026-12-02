#!/bin/sh
# run-kernel.sh NAME KERNEL DISPLAY STRESS_SECS -- boot-test an AMIX 040/060
# kernel in FS-UAE (A3000, 68060 + MMU), headless on an Xvfb DISPLAY.
#
# KERNEL boots three times from a fresh copy of base.hdf: twice in the box's
# memory layout (L1: 16 MB motherboard RAM, 128 MB at 0x08000000 = the
# kernel's region, 128 MB Zorro III RAM above it at 0x11000000 = 272 MB, as
# memspan sees the A3000 + Z3660), then once with 256 MB Z3 RAM (L2: 400 MB,
# the kernel then lands in the Z3 RAM).  Each boot runs guest/kt.sh.in (tests,
# STRESS_SECS of stress, move16 probes, shutdown -i0).
#
# In the current directory:
#   base.hdf  a COPY of an AMIX disk (never an original: the copy is written)
#   pvmk.hdf  pvmk in its hard disk form (pvmk-hdd-install), e.g. from the
#             pvmk tree:  mkadf ... -f pvmk.conf=<conf with default=> ...;
#             mkhdf -o pvmk.hdf -p PVMK,image=pvmk.adf,pri=4,bootblocks=2,pvbb
# KERNEL must have its root on the FS-UAE disk (SCSI 6, c6d0s1):
#   restamp-root.py unix-gate unix-gate-c6 --card 0 --unit 6
# Needs fs-uae, Xvfb (or $XVFB), python3 + PIL, the AMIX cross gcc on PATH
# (m68k-cbm-sysv4-gcc, for guest/m16.c) and an A3000 Kickstart ($KICKSTART).
# Results: NAME-*.log (serial), NAME-*.png (console), NAME-test.log (guest).
H=$(cd "$(dirname "$0")" && pwd)
N=$1 K=$2 D=$3 ST=$4
"$H/prep-disk.sh" base.hdf $N.hdf $ST $K > $N-prep.log 2>&1 || exit 1
i=0
for lay in L1 L1 L2
do
	i=`expr $i + 1`
	case $lay in
	L1) z3=128 ;;
	L2) z3=256 ;;
	esac
	log=$N-$i-$lay.log
	python3 -I "$H/amixemu.py" --pvmk-hdf pvmk.hdf --amix-hdf $N.hdf \
	    --kernel-path UNIX_Root:/usr/local/bin/ranlib --log $log \
	    --cpu-ram 128 --z3-ram $z3 \
	    --timeout 3000 --display $D &
	p=$!
	# console screenshot once multi-user should be up (boot ~90 s)
	( sleep 170; python3 -I "$H/shot.py" $D $N-$i-$lay.png ) &
	wait $p
	echo "$log rc=$?" >> $N-runs.txt
	wait
done
python3 -I "$H/ufsw.py" $N.hdf 128 /root/fsuae-test.log --read > $N-test.log
