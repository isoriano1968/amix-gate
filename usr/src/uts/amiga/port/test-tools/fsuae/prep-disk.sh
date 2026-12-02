#!/bin/sh
# prep-disk.sh BASE.hdf OUT.hdf STRESS_SECS KERNEL: a throwaway copy of an AMIX
# disk with the FS-UAE kernel test installed in place of files no emulator run
# needs: /etc/rc2.d/S99dtlogin = hook, /root/amix-bench.tar = test script,
# /usr/local/bin/ranlib (2019992 bytes) = KERNEL, zero-padded
# (boot UNIX_Root:/usr/local/bin/ranlib).
set -e
H=$(cd "$(dirname "$0")" && pwd)
cp "$1" "$2.tmp"
python3 -I "$H/guest/mk.py" "$3" "$2.kt.sh"
python3 -I "$H/ufsw.py" "$2.tmp" 128 /etc/rc2.d/S99dtlogin "$H/guest/hook.sh"
python3 -I "$H/ufsw.py" "$2.tmp" 128 /root/amix-bench.tar "$2.kt.sh"
python3 -I "$H/ufsw.py" --zero "$2.tmp" 128 /usr/local/bin/ranlib "$4"
rm -f "$2.kt.sh"
mv "$2.tmp" "$2"
