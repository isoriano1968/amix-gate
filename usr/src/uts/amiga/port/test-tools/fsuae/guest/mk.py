#!/usr/bin/env python3
"""mk.py STRESS_SECS OUT [M16_BINARY]: the guest test script (kt.sh.in with
the test sources and the uuencoded move16 test filled in)."""
import binascii, os, subprocess, sys, tempfile

d = os.path.dirname(os.path.abspath(__file__))
m16 = sys.argv[3] if len(sys.argv) > 3 else None
if not m16:
    m16 = os.path.join(tempfile.mkdtemp(), "m16")
    subprocess.run([os.environ.get("AMIX_CC", "m68k-cbm-sysv4-gcc"), "-O",
                    "-m68040", "-o", m16, os.path.join(d, "m16.c")], check=True)
data = open(m16, "rb").read()
uu = ["begin 755 /root/fsuae-t/m16"]
for i in range(0, len(data), 45):
    uu.append(binascii.b2a_uu(data[i:i + 45], backtick=True).decode().rstrip("\n"))
uu += ["`", "end"]
s = open(os.path.join(d, "kt.sh.in")).read().replace("@STRESS_SECS@", sys.argv[1])
s = s.replace("@M16_UU@", "\n".join(uu))
for k, f in (("@MEMHOLD_C@", "memhold.c"), ("@FORKSTRESS_C@", "forkstress.c"), ("@RLIM_C@", "rlim.c"),
             ("@RTGNODE_C@", "rtgnode.c")):
    s = s.replace(k, open(os.path.join(d, f)).read().rstrip("\n"))
open(sys.argv[2], "w").write(s)
