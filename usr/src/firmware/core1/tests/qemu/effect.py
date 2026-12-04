#!/usr/bin/env python3
"""effect.py DDR_FILE -- the 060's side of an effect session (as
demos/halloween and demos/xmas run one) against the REAL amix core in
qemu-system-arm -M xilinx-zynq-a9 (run.sh): opens a 640x480 context with the
overlay, hands ZFX_XMAS a logo (ZZ_EFFECT_IMAGE), then sends ZZ_EFFECT frames
of the Halloween spook (no effect word, as halloween 1 sends them) and of
ZFX_XMAS at moments of each of its scenes, and reports core 1's time a frame
(frames sent back to back, the PC's clock).  With OUT_DIR, one overlay
ms: the PC's clock over frames sent back to back, and core 1's own clock
(ZB_STATS_US, present to present): with QEMU_EXTRA='-icount shift=0' the
latter counts instructions (1 ns each), as a measure of work.
EFFECT_OUT=dir: one overlay picture per xmas moment as PPM (xmas-<t>.ppm),
to compare with the PC's.

  XMAS_LOGO=amix.tga   the logo to hand over (default: a made-up 360x134 one)

qemu runs core 1's code at its own speed, not the board's: the times only
compare the two effects (the Halloween intro runs ~56 fps on the board)."""
import mmap, os, struct, sys, time

RTG = 0x18000000
CTL, BLK, DATA = RTG + 0x07AFF000, RTG + 0x07AFC000, RTG + 0x06800000
RING, RING_SIZE, OVL = RTG + 0x07100000, 0x00600000, RTG + 0x06000000
W_MAGIC, W_STATE, W_SEQ, W_DATA_OFF, W_DATA_SIZE, W_FLAGS = range(6)
HB_MAGIC_READY, HB_IDLE, HB_POSTED, HB_DONE = 0x48425244, 0, 1, 3
ZB_MAGIC, ZB_WR, ZB_RD, ZB_FRAMES, ZB_ERROR, ZB_STATS_US = 0, 1, 2, 4, 5, 8
ZZGL_MAGIC, ZZGL_JOB_MAGIC = 0x5A5A474C, 0x5A474C53
ZZ_OPEN, ZZ_CLOSE, ZZ_OVERLAY, ZZ_EFFECT, ZZ_EFFECT_IMAGE = 1, 2, 5, 1000, 1002
ZFX_SPOOK, ZFX_XMAS, XMASFX_AMIX, XMASFX_SUN = 0, 1, 0, 1
WIDTH, HEIGHT, PITCH = 640, 480, 640 * 4

f = open(sys.argv[1], 'r+b')
out = os.environ.get('EFFECT_OUT')
m = mmap.mmap(f.fileno(), 0)
get = lambda b, w: struct.unpack_from('>L', m, b + 4 * w)[0]
def put(b, w, v): struct.pack_into('>L', m, b + 4 * w, v & 0xFFFFFFFF)
def wait(cond, secs, what):
    t = time.time()
    while time.time() - t < secs:
        if cond(): return time.time() - t
        time.sleep(0.01)
    sys.exit('FAIL: %s (state %d, magic %08x, error %08x)' % (what, get(CTL, W_STATE), get(BLK, ZB_MAGIC), get(BLK, ZB_ERROR)))

wr = 0
def cmd(op, payload=b''):
    """one command into the ring (no wrap needed for this test's few MB)"""
    global wr
    n = len(payload)
    data = struct.pack('>LL', op, n) + payload + b'\0' * ((8 - (8 + n) % 8) % 8)
    if wr + len(data) > RING_SIZE:
        sys.exit('FAIL: the test wrote more than the ring')
    m[RING + wr:RING + wr + len(data)] = data
    wr += len(data)
    put(BLK, ZB_WR, wr)

def frames(payloads):
    """the frames sent at once (core 1 takes them back to back): seconds a frame"""
    n = get(BLK, ZB_FRAMES)
    t = time.time()
    for p in payloads:
        cmd(ZZ_EFFECT, p)
    while get(BLK, ZB_FRAMES) != n + len(payloads):
        if time.time() - t > 300:
            sys.exit('FAIL: frames (error %08x)' % get(BLK, ZB_ERROR))
        time.sleep(0.001)
    return (time.time() - t) / len(payloads)

def logo():
    """RGBA, top row first: the TGA XMAS_LOGO names, else bands of colour"""
    p = os.environ.get('XMAS_LOGO')
    if p:
        d = open(p, 'rb').read()
        w, h, bpp, desc = d[12] | d[13] << 8, d[14] | d[15] << 8, d[16] // 8, d[17]
        px = d[18 + d[0]:]
        rows = []
        for y in range(h):
            sy = y if desc & 0x20 else h - 1 - y
            r = bytearray()
            for x in range(w):
                q = px[(sy * w + x) * bpp:(sy * w + x + 1) * bpp]
                r += bytes((q[2], q[1], q[0], q[3] if bpp == 4 else 255))
            rows.append(bytes(r))
        return w, h, b''.join(rows)
    w, h = 360, 134
    return w, h, b''.join(bytes(((x * 5) & 255, (y * 7) & 255, 200, 255)) for y in range(h) for x in range(w))

def grab(name):
    rows = []
    for y in range(HEIGHT):
        line = m[OVL + y * PITCH:OVL + y * PITCH + WIDTH * 4]
        rows.append(b''.join(bytes((line[i + 2], line[i + 1], line[i])) for i in range(0, len(line), 4)))
    with open(name, 'wb') as o:
        o.write(b'P6\n%d %d\n255\n' % (WIDTH, HEIGHT) + b''.join(rows))

wait(lambda: get(CTL, W_MAGIC) == HB_MAGIC_READY and get(CTL, W_STATE) == HB_IDLE, 120, 'core 1 ready')
for w in (ZB_MAGIC, ZB_WR, ZB_RD, ZB_FRAMES, ZB_ERROR):
    put(BLK, w, 0)
put(DATA, 0, ZZGL_JOB_MAGIC)
put(CTL, W_DATA_OFF, 0x06800000); put(CTL, W_DATA_SIZE, 4); put(CTL, W_FLAGS, 0)
put(CTL, W_SEQ, get(CTL, W_SEQ) + 1); put(CTL, W_STATE, HB_POSTED)
wait(lambda: get(BLK, ZB_MAGIC) == ZZGL_MAGIC, 30, 'server start')
cmd(ZZ_OPEN, struct.pack('>4L', WIDTH, HEIGHT, 0, 0))
cmd(ZZ_OVERLAY, struct.pack('>5L', PITCH, 0, WIDTH, HEIGHT, 0))
w, h, rgba = logo()
cmd(ZZ_EFFECT_IMAGE, struct.pack('>4L', ZFX_XMAS, XMASFX_AMIX, w, h) + rgba)
cmd(ZZ_EFFECT_IMAGE, struct.pack('>4L', ZFX_XMAS, XMASFX_SUN, 0, 0))
print('server runs, logo %dx%d handed over' % (w, h))

fl = lambda v: struct.pack('>f', v)
res, core = {}, {}
for name, payload in (('spook', lambda t: fl(t) + fl(0.5)),
                      ('xmas', lambda t: fl(t) + fl(0.5) + struct.pack('>L', ZFX_XMAS))):
    frames([payload(0.0)])                       # its pictures made, not timed
    for t0 in (5, 20.5, 30, 41, 50, 59):
        frames([payload(t0)])
        res[(name, t0)] = frames([payload(t0 + k / 25) for k in range(1, 9)]) * 1000
        core[(name, t0)] = get(BLK, ZB_STATS_US) / 1000
        if out and name == 'xmas':
            grab(os.path.join(out, 'xmas-%g.ppm' % t0))
if get(BLK, ZB_ERROR):
    sys.exit('FAIL: core 1 error %08x' % get(BLK, ZB_ERROR))
cmd(ZZ_CLOSE)
wait(lambda: get(CTL, W_STATE) in (HB_DONE, HB_IDLE) and get(BLK, ZB_MAGIC) != ZZGL_MAGIC, 30, 'server end')
T = (5, 20.5, 30, 41, 50, 59)
print('core 1 in qemu, ms a frame (present included), music level / beat 0.5:')
print('  t              ' + ''.join('%8g' % t for t in T))
for what, d in (('PC clock', res), ('core 1', core)):
    spook = sum(d[('spook', t)] for t in T) / len(T)
    for n in ('spook', 'xmas'):
        print('  %-6s %-8s ' % (n, what) + ''.join('%8.1f' % d[(n, t)] for t in T))
    print('  xmas / spook (%s): %.2f to %.2f' % (what, min(d[('xmas', t)] for t in T) / spook,
                                               max(d[('xmas', t)] for t in T) / spook))
print('PASS')
