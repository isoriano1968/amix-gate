#!/usr/bin/env python3
"""patch_sdpart_size.py -- ISSUE-200, applied to a copy of the stock
usr/sys/amiga/alien/sdpart.c (AMIX 2.1c).  Usage: patch_sdpart_size.py sdpart.c

Slice 0 is the whole device, but the stock sdpartition() returns at once
for it and leaves its size unknown, so sddevsize() answers 1234567 blocks
(602.8 MB) for slice 0 of every disk.  Every raw read or write of slice 0
is cut there: a 2 GB disk without an Amiga RDB (a NeXT disk for c1next)
cannot be read past 602.8 MB, and a smaller disk is "longer" than it is.

sdpartition() now asks the unit for its size when slice 0 is opened: READ
CAPACITY(10), issued like dd.c's REQUEST SENSE (a static buffer by vtop(),
sdqueue(), completion through the sdcom's intr), with the wait of this
file's own read() (sleep at sdspl() until done).  The answer is converted
to 512-byte blocks (dd.c counts in them on every unit: a 2048-byte CD-ROM
block is four).  A unit that does not answer keeps the stock behaviour.

The source is Commodore's and is not in this repository, and neither is
any of its text: every place is found by a fingerprint (port/src/
linepatch.py), and only our own lines are inserted.
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                "..", "..", "..", "..", "port", "src"))
from linepatch import apply, read, write  # noqa: E402

CAPACITY = [
    '/* AMIX 68040/68060 port, ISSUE-200: slice 0 is as long as the unit. */',
    'extern paddr_t\tvtop( );',
    'void\tsdqueue( );',
    '',
    'static struct sdcom\tcapcom;',
    'static ulong\t\tcapdata[2];\t/* last LBA, block length */',
    'static bool\t\tcapbusy,',
    '\t\t\tcapdone;',
    '',
    'static void',
    'capintr( cp)',
    'struct sdcom\t*cp;',
    '{',
    '',
    '\tcapdone = TRUE;',
    '\twakeup( (caddr_t)&capdone);',
    '}',
    '',
    'static int',
    'sdcapacity( dev)',
    'dev_t\tdev;',
    '{',
    '\tulong\tlast, per;',
    '\tint\ti, x;',
    '',
    '\twhile (capbusy)',
    '\t\tsleep( (caddr_t)&capbusy, PRIBIO);',
    '\tcapbusy = TRUE;',
    '\tcapdata[0] = capdata[1] = 0;',
    '\tcapcom.card = sdcard( dev);',
    '\tcapcom.unit = sdunit( dev);',
    '\tcapcom.reading = TRUE;',
    '\tcapcom.okay = FALSE;',
    '\tcapcom.status = 0xFF;',
    '\tfor (i=0; i<sizeof capcom.cdb; ++i)',
    '\t\tcapcom.cdb[i] = 0;',
    '\tcapcom.cdb[0] = 0x25;\t\t\t/* READ CAPACITY(10) */',
    '\tcapcom.addr = (caddr_t)vtop( (caddr_t)capdata, (struct proc *)0);',
    '\tcapcom.nbyte = sizeof capdata;',
    '\tcapcom.intr = capintr;',
    '\tcapdone = FALSE;',
    '\tx = sdspl( );',
    '\tsdqueue( &capcom);',
    '\twhile (not capdone)',
    '\t\tsleep( (caddr_t)&capdone, PRIBIO);',
    '\tsplx( x);',
    '\tif (capcom.okay and capcom.status == 0',
    '\tand capdata[1] >= BSIZE and capdata[1] % BSIZE == 0) {',
    '\t\tper = capdata[1] / BSIZE;',
    '\t\tlast = capdata[0];',
    '\t\tif (last < 0xFFFFFFFFUL / per)',
    '\t\t\tpartab[MINOR( dev)].len = (last+1) * per;',
    '\t}',
    '\tcapbusy = FALSE;',
    '\twakeup( (caddr_t)&capbusy);',
    '\treturn 0;',
    '}',
    '',
    '',
]

# (what, lines, sha256 of those lines, at, lines deleted there, lines inserted)
PLACES = [
    ('sdcapacity', 11, 'd293d914b539390db4e5306f7a9ec20cbbee48ea3de2f916a9b5721c705ac626', 0, 0, CAPACITY),
    ('sdpartition', 11, 'd293d914b539390db4e5306f7a9ec20cbbee48ea3de2f916a9b5721c705ac626', 10, 1, [
        '\t\treturn sdcapacity( dev);\t/* ISSUE-200 */',
    ]),
]

p = sys.argv[1]
lines = read(p)
if any("ISSUE-200" in l for l in lines):
    sys.exit("[FAIL] sdpart.c already carries the ISSUE-200 fix")
write(p, apply("sdpart.c", lines, PLACES))
print("      [ok] sdpartition: slice 0 sized by READ CAPACITY(10) (sdcapacity)")
