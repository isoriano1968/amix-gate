#!/usr/bin/env python3
"""restamp-root.py IN OUT --card C --unit U -- a copy of a 040-line kernel whose
root/swap device points at another SCSI card/unit, for emulator tests only.

Unlike tools/stamp-rootcard.py (which accepts only the stock c6d0 input), the
input may carry any card/unit stamp, e.g. the box kernel's card 1 unit 0
(c8d0s1).  Same two fields, same arithmetic:

  rootdev           .data, 4 bytes: makedevice(18, (slice << 4) | (card << 3) | unit)
  swapfile.bo_name  .data, 128 bytes: "/dev/dsk/c%xd0s%d"

The output differs from the input only inside those fields (checked).
"""
import argparse, os, struct, sys

BLOCK_MAJOR, L_BITSMINOR, L_MAXMIN = 18, 18, 0x3FFFF
BO_NAME, BO_NAME_LEN = 16, 128


def dev(card, unit, sl):
    return (BLOCK_MAJOR << L_BITSMINOR) | (((sl << 4) | (card << 3) | unit) & L_MAXMIN)


def node(card, unit, sl):
    return "/dev/dsk/c%xd0s%d" % ((card << 3) | unit, sl)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("inp"); ap.add_argument("out")
    ap.add_argument("--card", type=int, required=True)
    ap.add_argument("--unit", type=int, required=True)
    a = ap.parse_args()
    d = open(a.inp, "rb").read()
    shoff, = struct.unpack_from(">I", d, 32)
    shentsize, shnum, shstrndx = struct.unpack_from(">HHH", d, 46)
    sh = [struct.unpack_from(">10I", d, shoff + i * shentsize) for i in range(shnum)]
    def name(i):
        o = sh[shstrndx][4] + sh[i][0]
        return d[o:d.index(b"\0", o)].decode()
    idx = {name(i): i for i in range(shnum)}
    data, symtab = sh[idx[".data"]], sh[idx[".symtab"]]
    strt = sh[symtab[6]]
    syms = {}
    for o in range(symtab[4], symtab[4] + symtab[5], 16):
        st_name, st_value, _, _, _, st_shndx = struct.unpack_from(">IIIBBH", d, o)
        n = d[strt[4] + st_name:d.index(b"\0", strt[4] + st_name)].decode()
        if n in ("rootdev", "swapfile") and st_shndx == idx[".data"]:
            syms[n] = st_value
    if set(syms) != {"rootdev", "swapfile"}:
        sys.exit("restamp-root: rootdev/swapfile not in .data")
    off_rd = data[4] + syms["rootdev"]
    off_nm = data[4] + syms["swapfile"] + BO_NAME
    rd, = struct.unpack_from(">I", d, off_rd)
    old_nm = d[off_nm:off_nm + BO_NAME_LEN].split(b"\0", 1)[0].decode()
    if rd >> L_BITSMINOR != BLOCK_MAJOR or not old_nm.startswith("/dev/dsk/c"):
        sys.exit("restamp-root: unexpected input 0x%08x %r" % (rd, old_nm))
    out = bytearray(d)
    out[off_rd:off_rd + 4] = struct.pack(">I", dev(a.card, a.unit, 1))
    nm = node(a.card, a.unit, 2).encode()
    out[off_nm:off_nm + BO_NAME_LEN] = nm + b"\0" * (BO_NAME_LEN - len(nm))
    stray = [i for i in range(len(d)) if d[i] != out[i] and not
             (off_rd <= i < off_rd + 4 or off_nm <= i < off_nm + BO_NAME_LEN)]
    if stray:
        sys.exit("restamp-root: change outside the fields")
    open(a.out, "wb").write(out)
    print("%s: rootdev 0x%08x -> 0x%08x, swap %s -> %s" % (
        a.out, rd, dev(a.card, a.unit, 1), old_nm, nm.decode()))


main()
