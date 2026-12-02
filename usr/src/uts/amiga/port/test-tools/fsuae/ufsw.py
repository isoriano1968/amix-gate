#!/usr/bin/env python3
"""ufsw.py -- overwrite the CONTENTS of an existing file on an AMIX UFS disk
image in place (test copies only).  No allocation, no metadata change: the new
contents must fit in the file's current size and are padded to it with PAD.

  ufsw.py IMG START_BLOCK PATH NEWFILE [--pad '\\n']
  ufsw.py IMG START_BLOCK PATH --read          (print the contents)

UFS as in pvmk svc/ufs.c: 4.3BSD FFS, big-endian, superblock at 8192.
"""
import argparse, struct, sys


class Ufs:
    def __init__(self, path, start, rw):
        self.f = open(path, "r+b" if rw else "rb")
        self.base = start * 512
        sb = self.rd(8192, 2048)
        if struct.unpack_from(">I", sb, 1372)[0] != 0x011954:
            sys.exit("ufsw: no UFS superblock")
        g = lambda o: struct.unpack_from(">I", sb, o)[0]
        self.iblkno, self.cgoffset, self.cgmask = g(16), g(24), g(28)
        self.ncg, self.bsize, self.fsize, self.frag = g(44), g(48), g(52), g(56)
        self.nindir, self.inopb, self.ipg, self.fpg = g(116), g(120), g(184), g(188)

    def rd(self, off, n):
        self.f.seek(self.base + off)
        return self.f.read(n)

    def inode(self, ino):
        cg = ino // self.ipg
        cgstart = self.fpg * cg + self.cgoffset * (cg & ~self.cgmask)
        fa = cgstart + self.iblkno + (ino % self.ipg) // self.inopb * self.frag
        return self.rd(fa * self.fsize + (ino % self.inopb) * 128, 128)

    def bmap(self, di, lbn):
        if lbn < 12:
            return struct.unpack_from(">I", di, 40 + lbn * 4)[0]
        lbn -= 12
        n = self.nindir
        if lbn < n:
            ib = struct.unpack_from(">I", di, 88)[0]
            return struct.unpack_from(">I", self.rd(ib * self.fsize, self.bsize), lbn * 4)[0]
        lbn -= n
        ib = struct.unpack_from(">I", di, 92)[0]
        ib = struct.unpack_from(">I", self.rd(ib * self.fsize, self.bsize), lbn // n * 4)[0]
        return struct.unpack_from(">I", self.rd(ib * self.fsize, self.bsize), lbn % n * 4)[0]

    def size(self, di):
        hi, lo = struct.unpack_from(">II", di, 8)
        return hi << 32 | lo

    def extents(self, di):
        """(image offset, length) of each piece of the file's data."""
        size, out, lbn = self.size(di), [], 0
        while lbn * self.bsize < size:
            fa = self.bmap(di, lbn)
            if not fa:
                sys.exit("ufsw: sparse file")
            n = min(self.bsize, size - lbn * self.bsize)
            out.append((fa * self.fsize, n))
            lbn += 1
        return out

    def read(self, di):
        return b"".join(self.rd(o, n) for o, n in self.extents(di))

    def lookup(self, path):
        ino = 2
        for comp in [c for c in path.split("/") if c]:
            di = self.inode(ino)
            if struct.unpack_from(">H", di, 0)[0] & 0o170000 != 0o040000:
                sys.exit("ufsw: not a directory on the way to " + path)
            data, o, found = self.read(di), 0, None
            while o < len(data):
                d_ino, reclen, namlen = struct.unpack_from(">IHH", data, o)
                if reclen == 0:
                    break
                if d_ino and data[o + 8:o + 8 + namlen].decode("latin1") == comp:
                    found = d_ino
                    break
                o += reclen
            if not found:
                sys.exit("ufsw: not found: " + path)
            ino = found
        return ino


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("img"); ap.add_argument("start", type=int); ap.add_argument("path")
    ap.add_argument("new", nargs="?")
    ap.add_argument("--read", action="store_true")
    ap.add_argument("--pad", default="\n")
    ap.add_argument("--zero", action="store_true", help="pad with NUL bytes")
    a = ap.parse_args()
    fs = Ufs(a.img, a.start, rw=not a.read)
    ino = fs.lookup(a.path)
    di = fs.inode(ino)
    if struct.unpack_from(">H", di, 0)[0] & 0o170000 != 0o100000:
        sys.exit("ufsw: not a regular file")
    if a.read:
        sys.stdout.buffer.write(fs.read(di))
        return
    new = open(a.new, "rb").read()
    size = fs.size(di)
    if len(new) > size:
        sys.exit("ufsw: %s: %d bytes do not fit in %d" % (a.path, len(new), size))
    if a.zero:
        a.pad = "\0"
    new += (a.pad.encode() * size)[:size - len(new)]
    o = 0
    for off, n in fs.extents(di):
        fs.f.seek(fs.base + off)
        fs.f.write(new[o:o + n])
        o += n
    fs.f.flush()
    if fs.read(di) != new:
        sys.exit("ufsw: read-back differs")
    print("ufsw: %s (inode %d, %d bytes) rewritten in place" % (a.path, ino, size))


main()
