#!/usr/bin/env python3
# patch_z3660eth_int6.py KERNEL -- the z3660eth-int6 kit's wiring: runs the
# kit's z3660_intr.py (amix-gate port/src/patch_z3660_intr.py) on KERNEL with
# Z3660ETH_P2_ALONE=1, as tools/amix-kernel-040 --variant z3660 does in its
# relink-040-z3660intr.sh stage: p6int's CIA-B call -> z3660eth_p6, int2_tbl
# slot 4 -> z3660eth_p2, whose first call (z3660eth_p2_next) is the driver's
# z3660eth_none, not the A2065's aenintr.  kit-relink.sh and the AMIX
# Installer run it after linking, before patch_int2.py (which then chains the
# other kits' intr= in at z3660eth_p2_next).
import os
import runpy
import sys

if len(sys.argv) != 2:
    sys.exit("usage: patch_z3660eth_int6.py KERNEL")
os.environ["Z3660ETH_P2_ALONE"] = "1"
runpy.run_path(os.path.join(os.path.dirname(os.path.abspath(__file__)), "z3660_intr.py"),
               run_name="__main__")
