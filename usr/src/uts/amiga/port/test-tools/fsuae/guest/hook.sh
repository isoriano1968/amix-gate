#!/bin/sh
# FS-UAE kernel test hook (throwaway test copy only): start the test
case "$1" in
start)	/bin/sh /root/amix-bench.tar > /dev/null 2>&1 & ;;
esac
