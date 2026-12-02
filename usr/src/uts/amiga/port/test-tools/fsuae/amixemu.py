#!/usr/bin/env python3
"""amixemu.py -- boot an AMIX kernel in FS-UAE (A3000, 68060) through pvmk,
headless, with the serial console logged to a file.

  amixemu.py --pvmk-hdf P.hdf --amix-hdf A.hdf --log run.log
             --kernel-path UNIX_Root:/path | --kernel FILE
             [--boot-opts "-m #128"] [--until REGEX] [--timeout SECS]
             [--mem-probe] [--display :97]

pvmk boots from its PVMK partition (SCSI unit 5, HD boot block form), its
menu is stopped with 's', and AMIX boots natively on a writable COPY of an
AMIX disk on SCSI unit 6.  The kernel is read from that disk (--kernel-path;
prep-disk.sh puts it there) or sent with `boot ser:#N` (--kernel, crc32
checked; FS-UAE's serial port drops bytes at full speed, so this mostly
fails). The run ends when REGEX appears on the serial
line (default: the halt after `shutdown -i0`), FS-UAE exits, or the timeout.
Never give it an original disk image: AMIX writes to it.

Memory, as close to the A3000 + Z3660 as FS-UAE 3.2 gets: chip 2 MB,
motherboard RAM 16 MB at 0x07000000, "processor slot" RAM (mbresmem, at most
128 MB here) at 0x08000000 for the Z3660 CPU RAM, and Zorro III RAM with
z3mapping=uae at 0x11000000 (z3mem_start is ignored), above a hole, as the
box's Z3 RAM sits above its CPU RAM after pvmk's z3reloc.  pvmk puts the
kernel in the largest region, so --z3-ram 128 keeps it at 0x08000000.
"""
import argparse
import os
import pty
import re
import select
import subprocess
import sys
import time
import tty
import zlib

KICK = os.environ.get("KICKSTART", os.path.expanduser(
    "~/Documents/FS-UAE/Kickstarts/A3000.47.111.rom"))
XVFB = os.environ.get("XVFB", "Xvfb")
PROMPT = b"SORIX-ILOM-LDOM> "


class Uae:
    def __init__(self, a):
        self.master, slave = pty.openpty()
        tty.setraw(slave)
        self.slave = slave
        self.log = open(a.log, "ab")
        self.buf = b""
        opts = [
            "--amiga_model=A3000",
            f"--kickstart_file={a.kickstart}",
            f"--serial_port={os.ttyname(slave)}",
            "--uae_serial_direct=true",
            "--cpu=68060", "--fpu=68060", "--uae_mmu_model=68060",
            "--uae_cpu_compatible=true", "--uae_cpu_24bit_addressing=false",
            "--jit_compiler=0", "--uae_cpu_speed=max",
            "--chip_memory=2048", "--motherboard_ram=16384",
            f"--uae_mbresmem_size={a.cpu_ram}",
            f"--zorro_iii_memory={a.z3_ram * 1024}",
            "--uae_z3mapping=uae",
            "--floppy_drive_count=1", "--floppy_drive_speed=0",
            "--automatic_input_grab=0", "--fullscreen=0",
            "--sound_output=none", "--uae_sound_output=none",
            f"--hard_drive_0={os.path.abspath(a.pvmk_hdf)}",
            "--hard_drive_0_type=rdb", "--hard_drive_0_controller=scsi5",
            f"--hard_drive_1={os.path.abspath(a.amix_hdf)}",
            "--hard_drive_1_type=rdb", "--hard_drive_1_controller=scsi6",
        ] + a.uae
        env = dict(os.environ, DISPLAY=a.display)
        self.uae_log = open(a.log + ".uae", "wb")
        self.mark(f"fs-uae {' '.join(opts)}")
        self.proc = subprocess.Popen(["fs-uae"] + opts, env=env,
                                     stdout=self.uae_log,
                                     stderr=subprocess.STDOUT)

    def mark(self, text):
        self.log.write(f"\n### {time.strftime('%H:%M:%S')} {text}\n".encode())
        self.log.flush()

    def pump(self, timeout):
        r, _, _ = select.select([self.master], [], [], timeout)
        if not r:
            return b""
        try:
            d = os.read(self.master, 65536)
        except OSError:
            return b""
        self.log.write(d)
        self.log.flush()
        self.buf += d
        return d

    def expect(self, pattern, timeout):
        rx = re.compile(pattern)
        end = time.time() + timeout
        while True:
            m = rx.search(self.buf)
            if m:
                out, self.buf = self.buf[:m.end()], self.buf[m.end():]
                return m, out
            if time.time() > end:
                raise TimeoutError(pattern)
            if self.proc.poll() is not None:
                raise EOFError("fs-uae exited")
            self.pump(0.2)

    def send(self, data, delay=0.01):
        """Typed input: Paula has a one-byte receive buffer."""
        for b in data:
            os.write(self.master, bytes([b]))
            self.pump(delay)

    def send_bulk(self, data):
        """Raw bytes (a kernel): as fast as the pty takes them."""
        os.set_blocking(self.master, False)
        off, last = 0, time.time()
        try:
            while off < len(data):
                r, w, _ = select.select([self.master], [self.master], [], 1)
                if r:
                    try:
                        d = os.read(self.master, 65536)
                        self.log.write(d)
                        self.buf += d
                    except BlockingIOError:
                        pass
                if w:
                    try:
                        off += os.write(self.master, data[off:off + 256])
                    except BlockingIOError:
                        pass
                if time.time() - last > 30:
                    self.mark(f"sent {off}/{len(data)}")
                    last = time.time()
                if self.proc.poll() is not None:
                    raise EOFError("fs-uae exited")
        finally:
            os.set_blocking(self.master, True)

    def stop(self):
        if self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(10)
            except subprocess.TimeoutExpired:
                self.proc.kill()
        self.log.close()
        self.uae_log.close()


def boot_serial(u, a):
    data = open(a.kernel, "rb").read()
    crc = zlib.crc32(data) & 0xffffffff
    u.mark(f"kernel {a.kernel} {len(data)} bytes crc32 {crc:08x}")
    cmd = f"boot {a.boot_opts} ser:#{len(data)}".replace("  ", " ")
    u.send(cmd.encode() + b"\r")
    u.expect(rb"load: serial", 60)
    t0 = time.time()
    u.send_bulk(data)
    m, _ = u.expect(rb"load: crc32 ([0-9a-f]{8})|timeout after", 600)
    got = int(m.group(1), 16) if m.group(1) else -1
    u.mark(f"sent in {time.time() - t0:.0f} s; crc32 {got:08x} "
           f"{'OK' if got == crc else 'MISMATCH'}")
    if got != crc:
        raise EOFError("serial transfer failed")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pvmk-hdf", required=True)
    ap.add_argument("--amix-hdf", required=True)
    ap.add_argument("--kernel", help="send this kernel over serial (lossy in FS-UAE)")
    ap.add_argument("--kernel-path", help="boot this file from the AMIX root, "
                    "e.g. UNIX_Root:/stand/unix.gate")
    ap.add_argument("--log", required=True)
    ap.add_argument("--boot-opts", default="")
    ap.add_argument("--until", default=r"(?i)(halted|system is down|press any key|"
                    r"PANIC|panic:)")
    ap.add_argument("--settle", type=int, default=20,
                    help="seconds to keep logging after --until matched")
    ap.add_argument("--timeout", type=int, default=3600)
    ap.add_argument("--kickstart", default=KICK)
    ap.add_argument("--display", default=":97")
    ap.add_argument("--cpu-ram", type=int, default=128, help="MB at 0x08000000")
    ap.add_argument("--z3-ram", type=int, default=128, help="MB of Zorro III RAM")
    ap.add_argument("--mem-probe", action="store_true",
                    help="only pvmk's mem/cpu/part, no AMIX boot")
    ap.add_argument("--uae", action="append", default=[],
                    help="extra FS-UAE option, e.g. --uae=--uae_cpu_speed=real")
    a = ap.parse_args()

    for p in (a.pvmk_hdf, a.amix_hdf, a.kickstart):
        if not os.path.isfile(p):
            sys.exit(f"amixemu: no such file: {p}")
    xvfb = None
    if not os.path.exists(f"/tmp/.X11-unix/X{a.display[1:]}"):
        xvfb = subprocess.Popen([XVFB, a.display, "-screen", "0", "1024x768x24",
                                 "-nolisten", "tcp"], stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL)
        time.sleep(2)
    u = Uae(a)
    rc = 1
    try:
        u.expect(rb"Select: ", 300)
        u.send(b"s")
        u.expect(re.escape(PROMPT), 30)
        for c in (b"ver", b"cpu", b"mem", b"part"):
            u.send(c + b"\r")
            u.expect(re.escape(PROMPT), 60)
        if a.mem_probe:
            rc = 0
            return
        if a.kernel_path:
            cmd = f"boot {a.boot_opts} {a.kernel_path}".replace("  ", " ")
            u.mark(cmd)
            u.send(cmd.encode() + b"\r")
            u.expect(rb"load: ", 60)
        else:
            boot_serial(u, a)
        try:

            u.expect(a.until.encode(), a.timeout)
            u.mark("end pattern seen")
            end = time.time() + a.settle
            while time.time() < end and u.proc.poll() is None:
                u.pump(0.5)
            rc = 0
        except TimeoutError:
            u.mark("TIMEOUT")
            rc = 3
    except (TimeoutError, EOFError) as e:
        u.mark(f"FAILED: {e!r}")
    finally:
        u.mark(f"stop rc={rc}")
        u.stop()
        if xvfb:
            xvfb.terminate()
    sys.exit(rc)


if __name__ == "__main__":
    main()
