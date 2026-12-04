#!/usr/bin/env python3
# patch_z3660rtg_compat49.py KERNEL -- the z3660rtg-compat49 kit: cdevsw[49]
# (/dev/zz9000, the RTG node of the A3000 + Z3660 kernels up to m6-msp and
# the zz9000-z3660 kit) bound to the z3660rtg driver's entry points, so the
# userland that still opens /dev/zz9000 (S99zz9000, Xamix's older card code,
# the core 1 loaders, libs3d, amixstat ...) reaches the Z3660 RTG while it
# moves to /dev/z3660rtg, and the box's /dev/zz9000 (c 49 0) stays right for
# both kernels.  Runs z3660rtg_cdevsw.py (the z3660rtg kit's
# patch_z3660rtg_cdevsw.py, shipped under that name so kit-relink.sh does not
# run it a second time) with major 49: the six fields of slot 49 must be
# nodev, so a zz9000 driver in the same kernel stops the link.
import os, subprocess, sys

here = os.path.dirname(os.path.abspath(__file__))
sys.exit(subprocess.call([sys.executable, "-I", os.path.join(here, "z3660rtg_cdevsw.py"),
                          sys.argv[1], "49"]))
