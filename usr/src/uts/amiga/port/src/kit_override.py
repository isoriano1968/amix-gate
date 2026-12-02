#!/usr/bin/env python3
"""kit_override.py IN OUT [--weaken SYM]... [--keep SYM]...

The base-kernel step of a driver kit with KIT.info overrides=/keeps=
(vt040, audio, paula): a copy of the relocatable kernel IN where

  --weaken SYM   the one global definition of SYM becomes weak, so the
                 kit's strong SYM wins at `ld -r` and every reference binds
                 to it (the base body stays, unreferenced);
  --keep SYM     a new global symbol SYM_stock names the base body of SYM
                 (same section, value, size and type), for a kit that still
                 calls it.  SYM must be defined in .text.

The relink scripts did this with GNU objcopy (--weaken-symbol,
--add-symbol); this does it alone, the same way for amix-gate's
tools/kit-relink.sh and the AMIX Installer (kernel.py), so both give the
same image.  Nothing but the symbol table changes: the binding byte of
each weakened symbol, and the new symbols appended after the last one
(their names after the last string of the string table).  The new .symtab
and .strtab go to the end of the file; the old bytes stay where they were,
unreferenced.  Fails closed: a symbol not defined exactly once as a global,
or a SYM_stock already there.  Needs only python3.
"""
import struct
import sys

STB_GLOBAL, STB_WEAK = 1, 2
SHN_UNDEF = 0


def u16(b, o): return struct.unpack(">H", b[o:o + 2])[0]
def u32(b, o): return struct.unpack(">I", b[o:o + 4])[0]


def main(argv):
    if len(argv) < 3:
        sys.exit(__doc__)
    src, dst, rest = argv[1], argv[2], argv[3:]
    weaken, keep = [], []
    while rest:
        if len(rest) < 2 or rest[0] not in ("--weaken", "--keep"):
            sys.exit(__doc__)
        (weaken if rest[0] == "--weaken" else keep).append(rest[1])
        rest = rest[2:]
    b = bytearray(open(src, "rb").read())
    if b[:4] != b"\x7fELF" or b[4] != 1 or b[5] != 2 or u16(b, 16) != 1:
        sys.exit("kit_override: %s is not a big-endian 32-bit relocatable ELF" % src)
    shoff, shentsize, shnum, shstrndx = u32(b, 32), u16(b, 46), u16(b, 48), u16(b, 50)

    def sh(i):
        o = shoff + i * shentsize
        return dict(o=o, name=u32(b, o), type=u32(b, o + 4), offset=u32(b, o + 16),
                    size=u32(b, o + 20), link=u32(b, o + 24), entsize=u32(b, o + 36))
    secs = [sh(i) for i in range(shnum)]
    shs = secs[shstrndx]

    def secname(s):
        o = shs["offset"] + s["name"]
        return bytes(b[o:b.index(b"\0", o)]).decode()
    symtab = [s for s in secs if s["type"] == 2]
    if len(symtab) != 1:
        sys.exit("kit_override: %d symbol tables" % len(symtab))
    st = symtab[0]
    strs = secs[st["link"]]
    text = [i for i, s in enumerate(secs) if secname(s) == ".text"]
    syms = []
    for i in range(st["size"] // 16):
        o = st["offset"] + i * 16
        n = u32(b, o)
        name = bytes(b[strs["offset"] + n:b.index(b"\0", strs["offset"] + n)]).decode("latin-1")
        syms.append(dict(o=o, name=name, value=u32(b, o + 4), size=u32(b, o + 8),
                         info=b[o + 12], other=b[o + 13], shndx=u16(b, o + 14)))

    def the_global(name):
        hits = [s for s in syms if s["name"] == name and s["shndx"] != SHN_UNDEF
                and s["info"] >> 4 == STB_GLOBAL]
        if len(hits) != 1:
            sys.exit("kit_override: %s: %d global definitions, not one" % (name, len(hits)))
        return hits[0]

    names = set(s["name"] for s in syms)
    added = []
    for k in keep:
        s = the_global(k)
        if s["shndx"] not in text:
            sys.exit("kit_override: %s is not in .text" % k)
        if k + "_stock" in names:
            sys.exit("kit_override: %s_stock is there already" % k)
        added.append((k + "_stock", s))
    for w in weaken:
        s = the_global(w)
        b[s["o"] + 12] = (STB_WEAK << 4) | (s["info"] & 15)
    if added:
        strtab = bytearray(b[strs["offset"]:strs["offset"] + strs["size"]])
        symbytes = bytearray(b[st["offset"]:st["offset"] + st["size"]])
        for name, s in added:
            off = len(strtab)
            strtab += name.encode() + b"\0"
            symbytes += struct.pack(">IIIBBH", off, s["value"], s["size"],
                                    (STB_GLOBAL << 4) | (s["info"] & 15), s["other"], s["shndx"])
        while len(b) % 4:
            b.append(0)
        so = len(b)
        b += symbytes
        while len(b) % 4:
            b.append(0)
        to = len(b)
        b += strtab
        struct.pack_into(">II", b, st["o"] + 16, so, len(symbytes))
        struct.pack_into(">II", b, strs["o"] + 16, to, len(strtab))
    open(dst, "wb").write(b)
    print("kit_override: %s%s%s" % (
        "weakened " + " ".join(weaken) if weaken else "",
        "; " if weaken and added else "",
        "added " + " ".join(n for n, _ in added) if added else ""))


main(sys.argv)
