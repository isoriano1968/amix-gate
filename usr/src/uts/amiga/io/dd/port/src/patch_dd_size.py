#!/usr/bin/env python3
"""patch_dd_size.py -- ISSUE-200, applied to a copy of the stock
usr/sys/amiga/alien/dd.c (AMIX 2.1c).  Usage: patch_dd_size.py dd.c

ddread and ddwrite cut a raw transfer at the end of the device with
`size*BSIZE - uio_offset` and test only for an offset EQUAL to the end.
An offset past the end gives a negative uio_resid, and uiophysio is called
with it: the read fails with EFAULT and the caller's memory is not safe (a
binary search for a disk's end, as c1next does, met exactly that).  And
size*BSIZE is 32 bits: a device of 2 GB or more wraps.

Both now go through dd_clamp(): counted in blocks, a transfer that starts
at or past the end moves nothing (returns 0, as the stock code does at the
end itself), one that runs over the end is cut there.

The source is Commodore's and is not in this repository, and neither is
any of its text: every place is found by a fingerprint (port/src/
linepatch.py), and only our own lines are inserted.
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                "..", "..", "..", "..", "port", "src"))
from linepatch import apply, read, write  # noqa: E402

CLAMP = [
    '/* AMIX 68040/68060 port, ISSUE-200: the part of a raw transfer that lies',
    '** on the device.  Nonzero: it starts at or past the end, nothing moves.',
    '** Counted in 512-byte blocks, so no product overflows on a big disk. */',
    'static int',
    'dd_clamp( dev, uiop)',
    'dev_t dev;',
    'struct uio *uiop;',
    '{',
    '\tulong\tsize, blk, left, rem;',
    '',
    '\tif (uiop->uio_offset < 0)',
    '\t\treturn 1;',
    '\tsize = sddevsize( dev);',
    '\tblk = (ulong)uiop->uio_offset / BSIZE;',
    '\tif (blk >= size)',
    '\t\treturn 1;',
    '\tleft = size - blk;',
    '\t/* less than 2 GB left: cut at the end; more cannot be asked for */',
    '\tif (left <= 0x7FFFFFFFUL / BSIZE) {',
    '\t\trem = left*BSIZE - (ulong)uiop->uio_offset % BSIZE;',
    '\t\tif (uiop->uio_resid > 0 && (ulong)uiop->uio_resid > rem)',
    '\t\t\tuiop->uio_resid = (int)rem;',
    '\t}',
    '\treturn 0;',
    '}',
    '',
    '',
]

CUT = [
    '\tif (dd_clamp( dev, uiop))\t/* ISSUE-200 */',
    '\t\treturn 0;',
]

# (what, lines, sha256 of those lines, at, lines deleted there, lines inserted)
PLACES = [
    ('dd_clamp', 10, '6e2c9c41e70a75cc1328a29352444dde3190541c43fa119ed06851e19ee269f8', 0, 0, CLAMP),
    ('ddread', 10, '6e2c9c41e70a75cc1328a29352444dde3190541c43fa119ed06851e19ee269f8', 6, 4, CUT),
    ('ddwrite', 10, '0978afcec6febb29e5645d70bfcdb1f59102830b27deabcc25f7b54c0e7cb43f', 6, 4, CUT),
]

p = sys.argv[1]
lines = read(p)
if any("ISSUE-200" in l for l in lines):
    sys.exit("[FAIL] dd.c already carries the ISSUE-200 fix")
write(p, apply("dd.c", lines, PLACES))
print("      [ok] ddread, ddwrite: dd_clamp (past the end: nothing; over it: cut; in blocks)")
