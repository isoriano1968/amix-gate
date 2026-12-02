#!/usr/bin/env python3
"""shot.py DISPLAY OUT.png: screenshot of an Xvfb display (xwd -> PNG)."""
import struct, subprocess, sys
from PIL import Image
d = subprocess.run(["xwd", "-root", "-silent", "-display", sys.argv[1]],
                   capture_output=True, check=True).stdout
h = struct.unpack(">25I", d[:100])
w, hgt, bpl, ncol = h[4], h[5], h[12], h[19]
off = h[0] + ncol * 12
Image.frombuffer("RGBX", (w, hgt), d[off:off + bpl * hgt], "raw", "BGRX", bpl, 1
                 ).convert("RGB").crop((120, 110, 650, 660)).save(sys.argv[2])
