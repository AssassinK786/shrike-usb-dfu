#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR Apache-2.0
"""fi_load.py - load/store an SLG47910 bitstream on the Shrike-Fi over the CH9102 serial port (firmware env shrike_fi_ser).

  fi_load.py [-p PORT] [--baud 921600] [--reset] ping | info | load FILE | store FILE | boot | erase | probe

DTR/RTS: pyserial opens a port with DTR/RTS asserted by default, and on the Fi that RESETS the ESP32 (and drops the FPGA).
This tool sets dtr=False/rts=False on the Serial object BEFORE open(), so the lines are never pulsed by the open itself.
Whether the CH9102 driver (Linux ch341/cdc-acm, usbip, Windows) honours that is NOT yet verified on the board: check with
`ping` right after a loaded design is running (LED keeps blinking = no reset). --reset does the esptool classic hard reset
(RTS=EN low, DTR=GPIO0 high) on the open port and retries PING until the loader answers.
Frame: A5 5A 46 49 | cmd | seq | len16 | payload | crc32 (zlib) over cmd..payload.  Reply cmd|0x80, or 0xFF NAK.
"""
import argparse, struct, sys, time, zlib

SYNC = b"\xA5\x5A\x46\x49"
PING, INFO, SETBAUD, SETOFF, PROBE, BEGIN, DATA, END, BOOT, ERASE = 1, 2, 3, 4, 5, 0x10, 0x11, 0x12, 0x20, 0x30
ERRS = {1: "frame CRC", 2: "unknown command", 3: "bad state", 4: "bad argument/offset", 5: "image CRC mismatch",
        6: "FPGA configure failed", 7: "store write failed", 8: "no valid stored image"}
CHUNK = 1024


class Nak(Exception):
    pass


class Link:
    def __init__(self, ser):
        self.s, self.seq, self.retries = ser, 0, 0

    def _read_frame(self, deadline):
        """Skip non-frame bytes (boot/log text); return (cmd, seq, payload) or None on timeout/bad CRC."""
        buf = b""
        while time.time() < deadline:
            buf += self.s.read(max(1, self.s.in_waiting))
            i = buf.find(SYNC)
            if i < 0:
                buf = buf[-3:]
                continue
            buf = buf[i + 4:]
            while len(buf) < 4 and time.time() < deadline:
                buf += self.s.read(4 - len(buf))
            if len(buf) < 4:
                return None
            n = buf[2] | buf[3] << 8
            if n > 1100:
                continue
            while len(buf) < 8 + n and time.time() < deadline:
                buf += self.s.read(8 + n - len(buf))
            if len(buf) < 8 + n:
                return None
            if zlib.crc32(buf[:4 + n]) != struct.unpack("<I", buf[4 + n:8 + n])[0]:
                return None
            return buf[0], buf[1], buf[4:4 + n]
        return None

    def txn(self, cmd, payload=b"", timeout=1.0, tries=8):
        for attempt in range(tries):
            self.seq = (self.seq + 1) & 0xFF
            body = struct.pack("<BBH", cmd, self.seq, len(payload)) + payload
            self.s.write(SYNC + body + struct.pack("<I", zlib.crc32(body)))
            self.s.flush()
            r = self._read_frame(time.time() + timeout)
            if r and r[1] == self.seq:
                if r[0] == (cmd | 0x80):
                    return r[2]
                if r[0] == 0xFF:
                    err = r[2][0]
                    if err == 1:          # frame CRC error on the device: plain retry
                        self.retries += 1
                        continue
                    raise Nak("%s (code %d, extra %d)" % (ERRS.get(err, "?"), err, struct.unpack("<I", r[2][2:6])[0]))
            self.retries += 1
            self.s.reset_input_buffer()
        raise TimeoutError("no valid reply to command 0x%02x after %d tries" % (cmd, tries))


def open_port(port, baud, reset):
    import serial
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = port, baud, 0.05
    s.dtr = False          # BEFORE open(): the lines must not be pulsed by the open
    s.rts = False
    s.open()
    if reset:
        hard_reset(s)
    return s


def hard_reset(s):
    """esptool classic reset on the open port: IO0 high (DTR=False), EN low (RTS=True) 150 ms, EN released.
    DTR is re-asserted False before RTS (the usbip/Windows driver quirk: the two lines are applied together on a write)."""
    s.dtr = False; s.rts = False; time.sleep(0.05)
    s.dtr = False; s.rts = True; time.sleep(0.15)
    s.dtr = False; s.rts = False
    time.sleep(0.5)           # ROM + app boot; the stored image is loaded before the loader listens (~0.3 s + configure)
    s.reset_input_buffer()


def send_image(lk, target, data, verbose=True):
    crc = zlib.crc32(data)
    t0 = time.time()
    lk.txn(BEGIN, struct.pack("<BII", target, len(data), crc))
    for off in range(0, len(data), CHUNK):
        got = struct.unpack("<I", lk.txn(DATA, struct.pack("<I", off) + data[off:off + CHUNK]))[0]
        if got < off + len(data[off:off + CHUNK]):
            raise RuntimeError("device received count %d behind" % got)
        if verbose and (off // CHUNK) % 8 == 0:
            print("\r%5.1f %%" % (100.0 * off / len(data)), end="", file=sys.stderr, flush=True)
    t1 = time.time()
    lk.txn(END, timeout=25.0, tries=2)
    t2 = time.time()
    print("\rsent %d B in %.2f s (%.1f KB/s), END/%s %.2f s, retries %d, crc32 %08x" % (
        len(data), t1 - t0, len(data) / 1024.0 / max(t1 - t0, 1e-6), "configure" if target == 0 else "store",
        t2 - t1, lk.retries, crc), file=sys.stderr)


def info(lk):
    r = lk.txn(INFO)
    ver, cfg, st, tst, imgsz, scrc, baud, maxd = struct.unpack("<BBBBIIII", r[:20])
    extra = ""
    if len(r) >= 58:      # fields appended after v1 (older firmware: 44 bytes)
        up, cnt, cst, hw, off = struct.unpack("<IIBBI", r[44:58])
        extra = "  uptime %.1f s  configures %d (last: %s)  hw flag %d  power-off %d ms" % (
            up / 1000.0, cnt, {0: "none", 1: "ok", 2: "FAILED"}.get(cst, "?"), hw, off)
    print("proto %d  fw %s  FPGA configured: %s  store: %s (crc32 %08x)  image size %d  baud %d  max chunk %d%s" % (
        ver, r[20:44].split(b"\0")[0].decode(), bool(cfg), "valid" if st else "empty", scrc, imgsz, baud, maxd, extra))
    return r


def do_probe(lk):
    r = lk.txn(PROBE)
    print("probe (H2 register write/readback x16, needs the register test design): %s, raw %02x" % ("PASS" if r[0] else "FAIL", r[1]))
    return r[0]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[1])
    ap.add_argument("-p", "--port", default="/dev/ttyACM0")
    ap.add_argument("--baud", type=int, default=115200, help="switch to this rate after connecting (e.g. 460800, 921600); falls back on errors")
    ap.add_argument("--reset", action="store_true", help="explicit EN reset pulse via RTS before talking")
    ap.add_argument("--off", type=int, default=None, metavar="MS", help="FPGA power-off time before (re)load, 50..20000 ms (firmware default 3000)")
    ap.add_argument("--probe", action="store_true", help="after load/store/boot run the PROBE in the same session (opening the port resets the ESP32, which reconfigures the FPGA from the store)")
    ap.add_argument("cmd", choices=["ping", "info", "load", "store", "boot", "erase", "probe"])
    ap.add_argument("file", nargs="?")
    a = ap.parse_args()
    if a.cmd in ("load", "store") and not a.file:
        ap.error("%s needs FILE" % a.cmd)
    data = open(a.file, "rb").read() if a.file else b""
    s = open_port(a.port, 115200, a.reset)
    lk = Link(s)
    t0 = time.time()
    try:
        lk.txn(PING, b"fi_load", tries=40 if a.reset else 5, timeout=0.3 if a.reset else 1.0)
        if a.off is not None:
            lk.txn(SETOFF, struct.pack("<I", a.off))
        if a.cmd == "ping":
            print("pong %.0f ms" % ((time.time() - t0) * 1000)); return 0
        fast = a.baud != 115200 and a.cmd in ("load", "store")
        if fast:
            try:
                lk.txn(SETBAUD, struct.pack("<I", a.baud), tries=2)
                s.baudrate = a.baud
                time.sleep(0.05); s.reset_input_buffer()
                lk.txn(PING, b"fast", tries=3)
            except (TimeoutError, Nak):
                print("baud %d failed, falling back to 115200" % a.baud, file=sys.stderr)
                s.baudrate = 115200; time.sleep(0.2); s.reset_input_buffer()   # firmware reverts itself after 5 s of silence
                fast = False
                for _ in range(30):
                    try:
                        lk.txn(PING, tries=1, timeout=0.3); break
                    except TimeoutError:
                        pass
        if a.cmd == "info": info(lk)
        elif a.cmd == "load": send_image(lk, 0, data)
        elif a.cmd == "store": send_image(lk, 1, data)
        elif a.cmd == "boot": lk.txn(BOOT, timeout=25.0, tries=2); print("loaded from store")
        elif a.cmd == "probe":
            do_probe(lk)
        elif a.cmd == "erase": lk.txn(ERASE, timeout=3.0); print("store erased")
        if a.probe and a.cmd in ("load", "store", "boot"):
            if not do_probe(lk): return 2
        if fast:
            lk.txn(SETBAUD, struct.pack("<I", 115200), tries=2)
    except (TimeoutError, Nak, RuntimeError) as e:
        print("ERROR:", e, file=sys.stderr); return 1
    finally:
        print("total %.2f s" % (time.time() - t0), file=sys.stderr)
        s.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
