#!/usr/bin/env python3
"""kernel-compare.py -- compare two relinked AMIX 68040/68060 kernels symbol by symbol.

    kernel-compare.py [--quiet] [--allow FILE] REF NEW

The images may be laid out differently (a driver linked at another place
moves everything after it), so nothing is compared by address:

  * every named function and data object (STT_FUNC/STT_OBJECT, any binding;
    local names numbered by occurrence) present in both: st_size, and its
    bytes with every relocated field masked; its relocations by type,
    offset inside the symbol and target, a target being a named symbol plus
    offset (a section-symbol relocation is resolved to the named symbol that
    contains it);
  * the symbols only in REF and only in NEW (globals and locals apart);
  * the device switches (cdevsw, bdevsw, fmodsw): per major, the entry
    points bound, by name;
  * the boot chain (io_init[]), the level-2 chain (int2_tbl[]) and the
    level-6 call (p6int), with every small stub or wrapper on the way
    followed, and the chain pointers (z3660eth_p2_next, z3660eth_p6_next);
  * the stamps: build id, rootdev, the swap device name, the CACR immediate.

Prints a report; exits 0 when nothing differs except what --allow lists
(one symbol name per line, '#' comments; a difference of a listed symbol is
reported as "allowed").  An allow-file line "rename OLD NEW" compares a
driver renamed between the two: every symbol of NEW's kernel whose name
starts with NEW is read as OLD + the rest (z3660rtgopen as zz9000open, in
the symbol lists, the bodies, the relocation targets and the switches), so
the renamed driver is compared function by function with REF's.  Needs
only python3.
"""
import struct
import sys

R_68K_32 = 1
STT_OBJECT, STT_FUNC, STT_SECTION = 1, 2, 3
STB_LOCAL, STB_GLOBAL, STB_WEAK = 0, 1, 2
SWITCHES = {"cdevsw": 52, "bdevsw": None, "fmodsw": None}
NULLS = {"nodev", "nulldev", "nullflag", "nosys", None}


def u16(b, o): return struct.unpack(">H", b[o:o + 2])[0]
def u32(b, o): return struct.unpack(">I", b[o:o + 4])[0]
def i32(b, o): return struct.unpack(">i", b[o:o + 4])[0]


class Kernel(object):
    def __init__(self, path, renames=()):
        self.path = path
        b = self.b = open(path, "rb").read()
        so, se, sn, ss = u32(b, 32), u16(b, 46), u16(b, 48), u16(b, 50)
        self.sh = []
        for i in range(sn):
            o = so + i * se
            self.sh.append(dict(name=u32(b, o), type=u32(b, o + 4), offset=u32(b, o + 16),
                                size=u32(b, o + 20), link=u32(b, o + 24), info=u32(b, o + 28),
                                entsize=u32(b, o + 36)))
        base = self.sh[ss]["offset"]
        for s in self.sh:
            s["sname"] = b[base + s["name"]:b.index(b"\0", base + s["name"])].decode()
        self.secidx = {s["sname"]: i for i, s in enumerate(self.sh)}
        st = self.sh[self.secidx[".symtab"]]
        stro = self.sh[st["link"]]["offset"]
        self.syms = []
        for i in range(st["size"] // st["entsize"]):
            o = st["offset"] + i * st["entsize"]
            n = u32(b, o)
            name = b[stro + n:b.index(b"\0", stro + n)].decode("latin1")
            for old, new in renames:
                if name.startswith(new):
                    name = old + name[len(new):]
                    break
            self.syms.append(dict(i=i, name=name,
                                  value=u32(b, o + 4), size=u32(b, o + 8), type=b[o + 12] & 15,
                                  bind=b[o + 12] >> 4, shndx=u16(b, o + 14)))
        # named symbols per section, sorted, for resolving section-relative targets
        self.bysec = {}
        for s in self.syms:
            if s["name"] and s["type"] != STT_SECTION and 0 < s["shndx"] < 0xff00:
                self.bysec.setdefault(s["shndx"], []).append(s)
        for v in self.bysec.values():
            v.sort(key=lambda s: (s["value"], s["bind"] == STB_LOCAL, s["type"] != STT_FUNC))
        # relocations per target section
        self.rel = {}
        for s in self.sh:
            if s["type"] == 4:		# SHT_RELA
                lst = []
                for k in range(s["size"] // 12):
                    o = s["offset"] + k * 12
                    info = u32(b, o + 4)
                    lst.append((u32(b, o), info & 0xff, info >> 8, i32(b, o + 8)))
                lst.sort()
                self.rel[s["info"]] = lst
        # objects keyed by name (#n for repeated names)
        self.obj = {}
        seen = {}
        for s in self.syms:
            if s["type"] in (STT_OBJECT, STT_FUNC) and s["name"] and 0 < s["shndx"] < 0xff00:
                n = s["name"]
                seen[n] = seen.get(n, 0) + 1
                key = n if seen[n] == 1 else "%s#%d" % (n, seen[n])
                self.obj[key] = s
        self.glob = {s["name"]: s for s in self.syms
                     if s["bind"] in (STB_GLOBAL, STB_WEAK) and s["name"] and s["shndx"] != 0}

    def secname(self, i):
        return self.sh[i]["sname"] if 0 < i < len(self.sh) else "ABS" if i == 0xfff1 else "COM" if i == 0xfff2 else "UND"

    def where(self, shndx, off):
        """the named symbol of section shndx containing off -> name+delta"""
        best = None
        for s in self.bysec.get(shndx, ()):
            if s["value"] <= off:
                if best is None or s["value"] > best["value"] or \
                   (s["value"] == best["value"] and best["bind"] == STB_LOCAL and s["bind"] != STB_LOCAL):
                    best = s
            else:
                break
        if best is None:
            return "%s+0x%x" % (self.secname(shndx), off)
        d = off - best["value"]
        return best["name"] + ("+0x%x" % d if d else "")

    def named_at(self, shndx, off):
        """the named symbol starting at off whose extent covers it, if any"""
        best = None
        for s in self.bysec.get(shndx, ()):
            if s["value"] <= off < s["value"] + max(s["size"], 1):
                if best is None or s["value"] > best["value"]:
                    best = s
            elif s["value"] > off:
                break
        return best

    def target(self, symidx, addend, ref=None):
        """a relocation target by name: a named symbol + offset; a section-symbol
        target outside every named symbol's extent is given relative to the
        referring symbol ref (the same object file: a fixed distance)"""
        s = self.syms[symidx]
        if s["type"] == STT_SECTION:
            n = self.named_at(s["shndx"], addend)
            if n is None and ref is not None and ref["shndx"] == s["shndx"]:
                return "@self%+#x" % (addend - ref["value"])
            if n is None and self.sh[s["shndx"]]["type"] == 1:	# PROGBITS: a string literal?
                o = self.sh[s["shndx"]]["offset"] + addend
                z = self.b.find(b"\0", o, o + 256)
                t = self.b[o:z] if z > o else b""
                if t and all(32 <= c < 127 or c in (9, 10) for c in t):
                    return "str:%r" % t.decode()
            return self.where(s["shndx"], addend)
        return s["name"] + ("%+#x" % addend if addend else "")

    def relocs_in(self, shndx, lo, hi):
        out = []
        for off, typ, si, add in self.rel.get(shndx, ()):
            if lo <= off < hi:
                out.append((off, typ, si, add))
        return out

    def body(self, key):
        """(size, masked bytes, normalised relocations) of a named object"""
        s = self.obj[key]
        sec = self.sh[s["shndx"]]
        if sec["type"] == 8:		# NOBITS
            return s["size"], b"", ()
        lo, hi = s["value"], s["value"] + s["size"]
        raw = bytearray(self.b[sec["offset"] + lo:sec["offset"] + hi])
        rl = []
        covered = set()
        for off, typ, si, add in self.relocs_in(s["shndx"], lo, hi):
            n = {1: 4, 4: 4, 2: 2, 5: 2, 3: 1, 6: 1}.get(typ, 4)
            for k in range(off - lo, min(off - lo + n, len(raw))):
                raw[k] = 0
                covered.add(k)
            rl.append((off - lo, typ, self.target(si, add, s)))
        if s["type"] == STT_FUNC:
            # bsr.l/bra.l/bcc.l resolved by ld -r (no relocation left): a call
            # into another object moves with the layout; compare its target
            # by name when it is the start of a named function outside this one
            for k in range(0, len(raw) - 5, 2):
                if raw[k] & 0xf0 == 0x60 and raw[k + 1] == 0xff and k + 2 not in covered:
                    t = lo + k + 2 + i32(bytes(raw), k + 2)
                    if lo <= t < hi:
                        continue
                    n = self.named_at(s["shndx"], t)
                    n = n or self.named_at(s["shndx"], t + 1)
                    if n is not None and n["value"] == t:
                        raw[k + 2:k + 6] = b"\0\0\0\0"
                        rl.append((k + 2, "pc32", n["name"]))
            rl.sort(key=lambda x: x[0])
        return s["size"], bytes(raw), tuple(rl)

    def data_word_targets(self, name):
        """{offset: target} of the R_68K_32 relocations inside data object name"""
        s = self.glob.get(name) or self.obj.get(name)
        if s is None:
            return None, {}
        return s, {off - s["value"]: self.target(si, add)
                   for off, typ, si, add in self.relocs_in(s["shndx"], s["value"], s["value"] + s["size"])
                   if typ == R_68K_32}

    def calls(self, name):
        """the functions a (small) function refers to, in order"""
        s = self.glob.get(name) or self.obj.get(name)
        if s is None or s["shndx"] >= 0xff00:
            return []
        size = s["size"]
        if size == 0:		# an assembler label: up to the next named symbol
            nxt = [x["value"] for x in self.bysec.get(s["shndx"], ()) if x["value"] > s["value"]]
            size = min(min(nxt) - s["value"] if nxt else 0x40, 0x40)
        return [self.target(si, add) for off, typ, si, add in
                self.relocs_in(s["shndx"], s["value"], s["value"] + max(size, 2))]

    def word(self, name, off=0):
        s = self.glob.get(name)
        if s is None:
            return None
        sec = self.sh[s["shndx"]]
        return u32(self.b, sec["offset"] + s["value"] + off)

    def cstr(self, name, off=0, n=128):
        s = self.glob.get(name)
        if s is None:
            return None
        o = self.sh[s["shndx"]]["offset"] + s["value"] + off
        return self.b[o:o + n].split(b"\0")[0].decode("latin1")


def chain(k, name, depth=0, seen=None):
    """follow small stubs and wrappers from name: a list of lines"""
    seen = set() if seen is None else seen
    out = []
    s = k.glob.get(name) or k.obj.get(name)
    if s is None or name in seen:
        return out
    seen.add(name)
    small = s["size"] <= 0x60 and k.secname(s["shndx"]) == ".text"
    if not small:
        return out
    for t in k.calls(name):
        if t in ("cdevsw+0xa88",):
            continue
        out.append("  " * (depth + 1) + "-> " + t)
        if "+" not in t:
            out += chain(k, t, depth + 1, seen)
    return out


def switches(k):
    res = {}
    for sw in SWITCHES:
        s, t = k.data_word_targets(sw)
        if s is None:
            continue
        cnt = {"cdevsw": "cdevcnt", "bdevsw": "bdevcnt", "fmodsw": "fmodcnt"}[sw]
        n = k.word(cnt)
        es = SWITCHES[sw] or (s["size"] // n if n else 0)
        rows = {}
        for off, tg in t.items():
            if tg in NULLS or es == 0:
                continue
            rows.setdefault(off // es, []).append((off % es, tg))
        res[sw] = (es, {m: tuple(sorted(v)) for m, v in rows.items()})
    return res


def cacr(k):
    t = k.sh[k.secidx[".text"]]
    data = k.b[t["offset"]:t["offset"] + t["size"]]
    hits = []
    i = data.find(b"\x20\x3c")
    while i >= 0:
        if data[i + 6:i + 8] == b"\x23\xc0":
            r = [k.target(si, a) for off, typ, si, a in k.relocs_in(k.secidx[".text"], i + 8, i + 12)]
            if r and r[0] == "cacr":
                hits.append("%08x" % u32(data, i + 2))
        i = data.find(b"\x20\x3c", i + 2)
    return ",".join(hits) or "?"


def main():
    args = sys.argv[1:]
    quiet = "--quiet" in args
    args = [a for a in args if a != "--quiet"]
    allow = set()
    renames = []
    if "--allow" in args:
        i = args.index("--allow")
        for line in open(args[i + 1]):
            line = line.split("#")[0].strip()
            if line.startswith("rename "):
                w = line.split()
                if len(w) != 3:
                    sys.exit("bad allow line: %s" % line)
                renames.append((w[1], w[2]))
            elif line:
                allow.add(line)
        del args[i:i + 2]
    if len(args) != 2:
        sys.exit(__doc__)
    A, B = Kernel(args[0]), Kernel(args[1], renames)
    for old, new in renames:
        print("RENAME NEW %s* read as %s*" % (new, old))
    bad = 0

    def report(kind, name, text):
        nonlocal bad
        base = name.split("#")[0]
        tag = "allowed" if base in allow else "DIFF"
        if tag == "DIFF":
            bad += 1
        print("  [%s] %s %s: %s" % (tag, kind, name, text))

    print("REF %s\nNEW %s" % (A.path, B.path))
    print("== stamps")
    for what, fa, fb in (
            ("buildid", A.cstr("buildid"), B.cstr("buildid")),
            ("rootdev", "%08x" % (A.word("rootdev") or 0), "%08x" % (B.word("rootdev") or 0)),
            ("swap", A.cstr("swapfile", 0x18), B.cstr("swapfile", 0x18)),
            ("CACR", cacr(A), cacr(B))):
        print("  %-8s REF %-24s NEW %s%s" % (what, fa, fb, "" if fa == fb else "   <- differs"))
    for sec in (".text", ".data", ".bss"):
        sa, sb = A.sh[A.secidx[sec]]["size"], B.sh[B.secidx[sec]]["size"]
        print("  %-8s REF 0x%-22x NEW 0x%x (%+d)" % (sec, sa, sb, sb - sa))

    print("== device switches (entry points bound per major; nodev/nulldev left out)")
    sa, sb = switches(A), switches(B)
    for sw in SWITCHES:
        if sw not in sa or sw not in sb:
            continue
        ra, rb = sa[sw][1], sb[sw][1]
        for m in sorted(set(ra) | set(rb)):
            if ra.get(m) == rb.get(m):
                if not quiet:
                    print("  %s[%d] %s" % (sw, m, " ".join(t for _, t in ra[m])))
            else:
                report(sw, "%s[%d]" % (sw, m), "REF %s | NEW %s" % (
                    " ".join("%x:%s" % x for x in ra.get(m, ())) or "-",
                    " ".join("%x:%s" % x for x in rb.get(m, ())) or "-"))

    print("== chains")
    for k, tag in ((A, "REF"), (B, "NEW")):
        s, io = k.data_word_targets("io_init")
        print("  %s io_init: %s" % (tag, " ".join(io[o] for o in sorted(io))))
        for o in sorted(io):
            for line in chain(k, io[o]):
                print("    " + line)
        s, i2 = k.data_word_targets("int2_tbl")
        print("  %s int2_tbl: %s" % (tag, " ".join(i2[o] for o in sorted(i2))))
        for o in sorted(i2):
            for line in chain(k, i2[o]):
                print("    " + line)
        for p in ("z3660eth_p2_next", "z3660eth_p6_next"):
            s, t = k.data_word_targets(p)
            if s is not None:
                print("  %s %s = %s" % (tag, p, t.get(0, "0")))
                for line in chain(k, t.get(0, "")):
                    print("    " + line)
        print("  %s p6int calls: %s" % (tag, " ".join(x for x in k.calls("p6int") if "+" not in x)))

    print("== symbols")
    ga = {n for n, s in A.glob.items() if s["shndx"] != 0}
    gb = {n for n, s in B.glob.items() if s["shndx"] != 0}
    for n in sorted(ga - gb):
        report("global", n, "only in REF")
    for n in sorted(gb - ga):
        report("global", n, "only in NEW")
    for n in sorted(ga & gb):
        if (A.glob[n]["bind"], A.glob[n]["type"]) != (B.glob[n]["bind"], B.glob[n]["type"]):
            report("global", n, "binding/type %d/%d -> %d/%d" % (
                A.glob[n]["bind"], A.glob[n]["type"], B.glob[n]["bind"], B.glob[n]["type"]))
    la = {n for n, s in A.obj.items() if s["bind"] == STB_LOCAL}
    lb = {n for n, s in B.obj.items() if s["bind"] == STB_LOCAL}
    for n in sorted(la - lb):
        report("local", n, "only in REF")
    for n in sorted(lb - la):
        report("local", n, "only in NEW")

    print("== bodies (masked bytes + relocations by target)")
    same = 0
    for n in sorted(set(A.obj) & set(B.obj)):
        za, ma, ra = A.body(n)
        zb, mb, rb = B.body(n)
        if za != zb:
            report("body", n, "size %d -> %d" % (za, zb))
        elif ma != mb:
            d = next(i for i in range(len(ma)) if ma[i] != mb[i])
            report("body", n, "bytes differ at +0x%x" % d)
        elif ra != rb:
            d = next((x, y) for x, y in zip(ra + ((None,),) * 9, rb + ((None,),) * 9) if x != y)
            report("body", n, "relocation %r -> %r" % d)
        else:
            same += 1
    print("  %d named functions/objects identical" % same)
    print("== %s: %d difference(s) not allowed" % ("SAME" if bad == 0 else "DIFFERENT", bad))
    sys.exit(1 if bad else 0)


main()
