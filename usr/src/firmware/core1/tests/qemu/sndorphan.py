#!/usr/bin/env python3
"""sndorphan.py DDR_FILE -- the 060's side of a sound-only zzgl session (as
libmikmod's drv_hdmi or SDL's zzhdmi open one) against the REAL amix core in
qemu-system-arm -M xilinx-zynq-a9 (run.sh): checks that core 1 plays the
stream only up to ZB_SND_WR and silence after it, and that the server ends by
itself once its "program" is gone (no sound written, no command, no frame for
30 s).  qemu has no HDMI audio formatter, so the DMA position stays 0 and
only the first fill (120 ms) is written; that is enough to see the limit."""
import mmap, struct, sys, time

RTG = 0x18000000
CTL, BLK, DATA = RTG + 0x07AFF000, RTG + 0x07AFC000, RTG + 0x06800000
SND, HDMI, HDMI_SIZE = RTG + 0x07880000, RTG + 0x07CE0000, 3840 * 8
W_MAGIC, W_STATE, W_SEQ, W_DATA_OFF, W_DATA_SIZE, W_FLAGS = range(6)
HB_MAGIC_READY, HB_IDLE, HB_POSTED, HB_RUNNING, HB_DONE = 0x48425244, 0, 1, 2, 3
ZB_MAGIC, ZB_SND_ON, ZB_SND_WR = 0, 32, 33
ZZGL_MAGIC, ZZGL_JOB_MAGIC = 0x5A5A474C, 0x5A474C53
WR_BYTES = 4000                       # 1000 stream frames written, the rest not

f = open(sys.argv[1], 'r+b')
m = mmap.mmap(f.fileno(), 0)
get = lambda b, w: struct.unpack_from('>L', m, b + 4 * w)[0]
def put(b, w, v): struct.pack_into('>L', m, b + 4 * w, v & 0xFFFFFFFF)
def wait(cond, secs, what):
    t = time.time()
    while time.time() - t < secs:
        if cond(): return time.time() - t
        time.sleep(0.1)
    sys.exit('FAIL: %s (state %d, magic %08x)' % (what, get(CTL, W_STATE), get(BLK, ZB_MAGIC)))

wait(lambda: get(CTL, W_MAGIC) == HB_MAGIC_READY and get(CTL, W_STATE) == HB_IDLE, 120, 'core 1 ready')
print('core 1 ready')
m[SND:SND + 32768 * 4] = struct.pack('>2h', 0x1234, -0x1234) * 32768   # a stale stream everywhere
m[HDMI:HDMI + HDMI_SIZE] = b'\x55' * HDMI_SIZE                          # not what core 1 writes
put(BLK, ZB_MAGIC, 0); put(BLK, ZB_SND_ON, 0); put(BLK, ZB_SND_WR, 0)
put(DATA, 0, ZZGL_JOB_MAGIC)
put(CTL, W_DATA_OFF, 0x06800000); put(CTL, W_DATA_SIZE, 4); put(CTL, W_FLAGS, 0)
put(CTL, W_SEQ, get(CTL, W_SEQ) + 1); put(CTL, W_STATE, HB_POSTED)
wait(lambda: get(BLK, ZB_MAGIC) == ZZGL_MAGIC, 30, 'server start')
print('server runs')
put(BLK, ZB_SND_WR, WR_BYTES)
put(BLK, ZB_SND_ON, 1)
time.sleep(2)
fr = [struct.unpack_from('<2h', m, HDMI + 4 * i) for i in range(HDMI_SIZE // 4)]
played = sum(1 for x in fr[:1000] if x == (0x1234, -0x1234))
silent = sum(1 for x in fr[1000:5760] if x == (0, 0))
print('HDMI ring: %d/1000 written frames played, %d/4760 frames after ZB_SND_WR silent' % (played, silent))
if played != 1000 or silent != 4760:
    sys.exit('FAIL: the sound limit')
t = wait(lambda: get(CTL, W_STATE) in (HB_DONE, HB_IDLE) and get(BLK, ZB_MAGIC) != ZZGL_MAGIC, 60, 'orphaned server end')
print('server ended by itself after %.1f s more (state %d, ZB_SND_ON %d)' % (t + 2, get(CTL, W_STATE), get(BLK, ZB_SND_ON)))
if any(m[HDMI:HDMI + HDMI_SIZE]):
    sys.exit('FAIL: HDMI ring not silent after the end')
print('PASS')
