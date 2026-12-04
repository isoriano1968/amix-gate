#!/bin/sh
# run.sh ELF TEST.py -- a core 1 image in qemu-system-arm's Zynq-7000 (1 GB DDR
# as a shared file) with TEST.py as the 060 (games/ioquake3's harness, made general):
#   tests/qemu/run.sh cores/amix/build/amix.elf tests/qemu/sndorphan.py
# QEMU_EXTRA: more qemu options (e.g. '-icount shift=0')
here=$(cd "$(dirname "$0")" && pwd)
QEMU=${QEMU_SYSTEM_ARM:-$HOME/opt/qemu/usr/bin/qemu-system-arm}
ddr=/dev/shm/zynq-c1.$$
rm -f "$ddr"
"$QEMU" -M xilinx-zynq-a9 -m 1G -nographic -monitor none -serial null \
    -object memory-backend-file,id=ddr,size=1G,mem-path="$ddr",share=on -machine memory-backend=ddr \
    -device loader,file="$1",cpu-num=0 $QEMU_EXTRA &
q=$!
trap 'kill $q 2>/dev/null; rm -f "$ddr"' EXIT INT TERM
while [ ! -s "$ddr" ]; do sleep 0.2; done
python3 -I "$2" "$ddr"
