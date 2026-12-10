#!/usr/bin/env python3
"""Load a RAM binary through the HR_C7000 boot ROM and print what it says on the UART. No flash access.

    ./load.py /dev/ttyUSB0 build/test.bin      (radio OFF, cable in; then switch it on)
    ./load.py --self-test build/test.bin       (no radio: checks the frames against a fake ROM)
"""
import argparse
import re
import sys
import time
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parent / d) for d in ("RadioFoundry/stub", "RadioFoundry/tools")]
import stubtool  # noqa: E402  (upstream's ROM protocol: greeting window, echo, retries)


# Upstream takes any "00 xx xx 03" for the ROM giving up. An ack with a damaged first byte (00 05 00 03, seen on this
# radio) matches that too and aborts the load. Accept only the real sign-offs, so a damaged ack just resends the block.
stubtool.rom_sign_off = lambda b: bytes(b) in (b"\x00\x10\x00\x03", b"\x00\xc0\x00\x03")


# This radio / cable puts our own bytes back on the receive line, often damaged, and sometimes loses the ack's first
# byte. So: collect everything until the line goes quiet and judge the tail. "05 00 03" is the ROM's accept; a block
# damaged on the way gets 02 0a 00 03 and is sent again.
def rom_ack(self, sent, timeout):
    end, buf = time.monotonic() + timeout, b""
    while time.monotonic() < end:
        chunk = self.read_exact(1, 0.05)
        if chunk:
            buf += chunk
        elif buf.endswith(stubtool.ROM_ACK[1:]):
            return True, b""
        elif buf.endswith(stubtool.ROM_NAK):
            break
    if sent[1] == 0x1B:     # start: the program talks at once and buries the ack, so show what came and carry on
        self.log("after start: %r" % buf.decode("ascii", "replace"))
        return True, b""
    return False, buf[-16:]


stubtool.Radio.rom_ack = rom_ack


def whiten(image):
    """XOR all but the first 256 bytes with xorshift32 (start.S undoes it). Also covers the block padding."""
    out, x = bytearray(image + bytes(-len(image) % 256)), 0x2545F491
    # the rest of the first 256 bytes is unused padding after the startup code; the long zero run there reset the radio, so vary it
    end = len(out[:0x100].rstrip(b"\0")) + 3 & ~3
    assert end <= 0x80, "startup code grew past 0x80"
    out[end:0x100] = bytes((i * 73 + 41) & 255 for i in range(0x100 - end))
    # word sum of every 4 KB of the plain image, at 0x80: fd/main.c compares them with what is in RAM
    plain = image + bytes(-len(image) % 4)
    assert len(plain) <= 32 * 4096
    for at in range(0, len(plain), 4096):
        part = plain[max(at, 256):at + 4096]
        total = sum(int.from_bytes(part[i:i + 4], "little") for i in range(0, len(part), 4)) & 0xFFFFFFFF
        out[0x80 + at // 1024:0x84 + at // 1024] = total.to_bytes(4, "little")
    for i in range(256, len(out), 4):
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
        out[i:i + 4] = (int.from_bytes(out[i:i + 4], "little") ^ x).to_bytes(4, "little")
    return bytes(out)


def load(port, image, slow=True, wait=120):
    radio = stubtool.Radio(port)
    radio.info = 0
    radio.hello = lambda *a, **k: (0, 0)    # upstream expects its own monitor to answer; ours is not one
    radio.start(wait=wait, stub=image, load=0x10000, slow=slow)


class FakeRom:
    """Greets, takes 0x18 blocks into ram, starts on 0x1B."""
    def __init__(self):
        self.rx, self.ram, self.entry, self.timeout = bytearray(stubtool.ROM_HELLO), bytearray(), None, 0.1

    def write(self, d):
        if d[1] in (0x18, 0x1B):
            assert d[2] == sum(d[4:]) & 255 and d[3] == 3, "bad frame"
            if d[1] == 0x18:
                at = int.from_bytes(d[4:8], "big") - 0x10000
                assert 0 <= at <= len(self.ram) and len(d) == 268
                self.ram[at:at + 256] = d[12:]
                if at == 256:    # every time, as block 19 does on the radio
                    self.rx += d[40:] + b"\x00" + stubtool.ROM_ACK[1:]    # crosstalk, then a damaged ack
                    return len(d)
            else:
                self.entry = int.from_bytes(d[4:8], "big")
            self.rx += b"DM32 start\r\n" if d[1] == 0x1B else stubtool.ROM_ACK    # the program buries the start ack
        return len(d)

    def read(self, n):
        out, self.rx = bytes(self.rx[:n]), self.rx[n:]
        return out

    def reset_input_buffer(self):
        self.rx.clear()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("port", nargs="?")
    ap.add_argument("image", type=Path)
    ap.add_argument("--self-test", action="store_true")
    a = ap.parse_args()
    image = whiten(a.image.read_bytes())
    if a.self_test:
        rom = FakeRom()
        load(rom, image, slow=False, wait=5)
        assert rom.ram[:len(image)] == image and rom.entry == 0x10000
        run = max(len(m.group()) for m in re.finditer(rb"(.)\1*", image, re.S))
        assert run <= 8, "run of %d equal bytes left" % run
        print("self-test OK")
        return
    if not a.port:
        ap.error("port required")
    import serial
    port = serial.Serial(port=None, baudrate=115200, timeout=0.1, write_timeout=3)
    port.dtr = port.rts = False
    port.port = a.port
    port.open()
    print("Radio OFF, cable seated. Now switch it on.")
    while True:
        try:
            load(port, image)
            break
        except stubtool.DumpError as e:
            print("load failed: %s\n\n>>> Switch the radio OFF, wait 3 s, switch it ON again (Ctrl-C to quit)" % e)
            port.reset_input_buffer()
    print("--- radio output (Ctrl-C to stop) ---")
    try:
        while True:
            sys.stdout.write(port.read(256).decode("ascii", "replace"))
            sys.stdout.flush()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
