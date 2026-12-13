"""PerryNet v1 peer for the release Browser and Telnet in native Fab's UART1."""
import binascii
import os
from pathlib import Path
import select
import struct
import threading
import time
import tty


class PerryNet:
    expected = [b"/", b"/img/frogfind_au.gif"]

    def __init__(self, telnet=False):
        self.telnet = telnet
        self.nettest = False
        self.opens = self.lookups = self.rejoins = self.reads = 0
        self.close_attempts = self.nettest_lookups = 0
        self.master, self.slave = os.openpty()
        tty.setraw(self.slave)
        self.stop = threading.Event()
        self.worker = threading.Thread(target=self.serve, daemon=True)
        self.response = None
        self.requests = []
        self.closed = 0
        self.worker.start()

    def command(self, root, sd):
        files = Path(root) / "share/fab-agon-emulator"
        return ["env", "SDL_VIDEODRIVER=x11", "SDL_AUDIODRIVER=dummy",
                str(Path(root) / "bin/fab-agon-emulator"), "--renderer", "sw",
                "--mos", str(files / "mos_platform.bin"), "--vdp", str(files / "vdp_platform.so"),
                "--sdcard", str(sd), "--uart1-device", os.ttyname(self.slave),
                "--uart1-baud", "9600"]

    def close(self):
        self.stop.set()
        self.worker.join()
        os.close(self.master)
        os.close(self.slave)

    def send(self, op, seq, channel, payload):
        frame = struct.pack("<BBBBH", 1, op, seq, channel, len(payload)) + payload
        frame += struct.pack("<H", binascii.crc_hqx(frame, 0xffff))
        wire = frame.replace(b"\xdb", b"\xdb\xdd").replace(b"\xc0", b"\xdb\xdc")
        for b in b"\xc0" + wire + b"\xc0":
            os.write(self.master, bytes([b]))
            time.sleep(1 / 960)

    def serve(self):
        pending = b""
        while not self.stop.is_set():
            if not select.select([self.master], [], [], .1)[0]:
                continue
            pending += os.read(self.master, 512)
            while b"\xc0" in pending:
                wire, pending = pending.split(b"\xc0", 1)
                if wire:
                    self.handle(wire.replace(b"\xdb\xdc", b"\xc0").replace(b"\xdb\xdd", b"\xdb"))

    def handle(self, frame):
        version, op, seq, ch, n = struct.unpack_from("<BBBBH", frame)
        data = frame[6:-2]
        assert version == 1 and len(data) == n
        assert binascii.crc_hqx(frame[:-2], 0xffff) == int.from_bytes(frame[-2:], "little")
        status, reply = 0, b""
        if op == 1:
            reply = bytes([0, 4, 0, 2, 8, 2, 127, 0, 0, 0]) + b"PerryNet\0"
        elif op == 0x12:
            self.rejoins += 1
        elif op == 0x14:
            reply = b"\x03\x01" + bytes(26)
        elif op == 0x20 and data == b"example.com":
            self.nettest_lookups += 1
            if self.telnet and self.nettest_lookups == 1:
                status = 7
            else:
                self.nettest = True
                reply = bytes([192, 0, 2, 1])
        elif self.nettest:
            if op == 0x30:
                assert data == b"\x09192.0.2.1\x50\x00\x03"
                reply = bytes([1, 192, 168, 0, 15, 123, 200])
            elif op == 0x32:
                assert b"Host: example.com" in data
                reply = struct.pack("<H", len(data))
            elif op == 0x35:
                reply = b"HTTP/1.1 200 OK\r\n\r\n"
            else:
                assert op == 0x31
                self.nettest = False
        elif op == 0x20:
            assert data == b"frogfind.au"
            self.lookups += 1
            if not self.telnet and self.lookups <= 2:
                status = 7
            else:
                reply = bytes([192, 0, 2, 113])
        elif op == 0x30:
            print("PerryNet TCP open:", data, flush=True)
            port = 23 if self.telnet and self.opens else 80
            assert data == b"\x0b192.0.2.113" + struct.pack("<HB", port, 3)
            self.opens += 1
            self.request = b""
            if self.opens == 1:
                status = 7
            else:
                reply = bytes([1, 192, 168, 0, 15, 123, 200])
        elif op == 0x32:
            reply = struct.pack("<H", len(data))
            self.request += data
            if self.request.endswith(b"\r\n\r\n"):
                path = self.request.split()[1]
                self.requests.append(path)
                print("PerryNet request:", path, flush=True)
                self.response = b"HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: "
                if path == b"/":
                    self.response += (b"text/html\r\n\r\n<title>FrogFind!</title>"
                                      b'<img src="img/frogfind_au.gif" alt="FrogFind">'
                                      b"<p>Search</p>" + b" " * 1800)
                else:
                    assert path == b"/img/frogfind_au.gif"
                    self.response += b"image/gif\r\n\r\nGIF89a" + bytes(8192)
        elif op == 0x35:
            count = int.from_bytes(data, "little")
            assert 0 < count <= (96 if self.telnet else 48)
            if self.telnet:
                self.reads += 1
                if self.reads == 1:
                    reply = b"Connected\r\n"
            elif self.response is None:
                status = 4
            else:
                reply, self.response = self.response[:count], self.response[count:]
        elif op == 0x31:
            assert ch == 1
            self.close_attempts += 1
            if self.telnet and self.close_attempts == 1:
                return  # A lost TCP_CLOSE must not strand the channel.
            self.closed += 1
            self.response = None
        else:
            raise AssertionError(f"Unknown op {op:02x}")
        self.send(0x80, seq, ch, bytes([status]) + reply)
        if self.response == b"":
            self.send(0x81, 0, ch, b"\x11")
            self.response = None
