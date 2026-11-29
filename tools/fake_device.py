#!/usr/bin/env python3
"""Fake Huidu single-colour card for host testing (UDP, protocol per docs/PROTOCOL.md).

Independent implementation (Python) so it cross-checks the C library.
Usage: fake_device.py [--port 6101] [--bind 127.0.0.1] [--log]
Keeps state (brightness, power, time) and exposes it via `state` for tests.
"""
import argparse
import socket
import struct

GUID = bytes.fromhex("10ff126e1415167a5819011b1c1d0001")
HEADER_LEN = 27


def checksum(b: bytes) -> int:
    return sum(b) & 0xFFFF


def parse_request(d: bytes):
    """Return (cmd, guid, msg_id, payload) or None if the frame is invalid."""
    if len(d) < 30 or d[:2] != b"HT" or d[-1] != 0xAA:
        return None
    if struct.unpack(">H", d[2:4])[0] != HEADER_LEN or struct.unpack(">H", d[4:6])[0] != len(d):
        return None
    if checksum(d[:-3]) != struct.unpack(">H", d[-3:-1])[0]:
        return None
    return d[6], d[7:23], struct.unpack(">I", d[23:27])[0], d[27:-3]


def build_reply(guid: bytes, cmd: int, status: int, msg_id: int, payload: bytes) -> bytes:
    b = b"HR" + guid + struct.pack(">HBBHI", 28, cmd, status, len(payload), msg_id) + payload
    return b + struct.pack(">H", checksum(b)) + b"\xAA"


class Card:
    def __init__(self):
        self.brightness_raw = 25
        self.screen_on = True
        self.local_time = None
        self.rebooted = False
        self.width, self.height = 64, 16
        self.name = b"fake-W2"
        self.firmware = b"V5.01.1300"

    def get_params(self, payload: bytes) -> bytes:
        hdr = struct.unpack(">H", payload[:2])[0]
        masks = payload[2:hdr]
        out = bytearray(payload[:hdr])
        m = list(masks) + [0] * 8
        d = bytearray()
        # m1
        if m[0] & 1: d += struct.pack(">H", self.width)
        if m[0] & 2: d += struct.pack(">H", self.height)
        for bit in range(2, 8):
            if m[0] & (1 << bit): d += b"\x03" if bit == 2 else b"\x00"
        # m2: b0..b3 u8, b4 u32, b5 24B, b6 u32, b7 u32
        for bit, sz in enumerate((1, 1, 1, 1, 4, 24, 4, 4)):
            if m[1] & (1 << bit): d += bytes(sz)
        # m3
        for bit, sz in enumerate((4, 16, 72, 24, 8, 7, 14, 4)):
            if m[2] & (1 << bit):
                if bit == 2: d += self.name.ljust(72, b"\0")
                elif bit == 6: d += bytes([0, 0, self.brightness_raw, 49, 49]) + bytes(9)
                else: d += bytes(sz)
        # m4: model u16, programs u16, current u16, status u8, baud u32, fw 32B, date 4B
        for bit, sz in enumerate((2, 2, 2, 1, 4, 32, 4)):
            if m[3] & (1 << bit):
                if bit == 0: d += struct.pack(">H", 145)
                elif bit == 5: d += self.firmware.ljust(32, b"\0")
                else: d += bytes(sz)
        # m5
        for bit, sz in enumerate((1, 1, 2, 2, 1, 2, 2, 4)):
            if m[4] & (1 << bit):
                if bit == 5: d += struct.pack(">H", self.width)
                elif bit == 6: d += struct.pack(">H", self.height)
                else: d += bytes(sz)
        return bytes(out) + bytes(d)

    def handle(self, cmd: int, payload: bytes):
        """Return (status, reply_payload)."""
        if cmd == 0x1B:
            return 0, self.get_params(payload)
        if cmd == 0x15:
            if len(payload) != 15 or payload[0] != 15: return 8, b""
            self.brightness_raw = payload[3]
            return 0, b""
        if cmd == 0x14:
            if len(payload) != 14 or payload[0] != 14: return 8, b""
            self.local_time = struct.unpack(">I", payload[1:5])[0]
            return 0, b""
        if cmd == 0x27:
            if len(payload) != 9 or payload[0] != 8: return 8, b""
            if payload[1:3] == b"\x00\x00" or payload[1:4] == b"\x00\x00\x01":
                self.screen_on = payload[8] == 0
            return 0, b""
        if cmd == 0x16:
            self.rebooted = True
            return 0, b""
        return 2, b""


def serve(sock: socket.socket, card: Card, log=False, stop=None):
    sock.settimeout(0.2)
    while not (stop and stop()):
        try:
            data, addr = sock.recvfrom(2048)
        except socket.timeout:
            continue
        req = parse_request(data)
        if req is None:
            if log: print("bad frame", data.hex())
            continue
        cmd, guid, msg_id, payload = req
        if cmd != 0x1B and guid != GUID:
            sock.sendto(build_reply(GUID, cmd, 5, msg_id, b""), addr)  # IDENTIFIER_ERROR
            continue
        status, out = card.handle(cmd, payload)
        if log: print(f"cmd {cmd:#04x} -> status {status}")
        sock.sendto(build_reply(GUID, cmd, status, msg_id, out), addr)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=6101)
    ap.add_argument("--bind", default="127.0.0.1")
    ap.add_argument("--log", action="store_true")
    a = ap.parse_args()
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind((a.bind, a.port))
    print(f"fake card on {a.bind}:{a.port}", flush=True)
    serve(s, Card(), a.log)


if __name__ == "__main__":
    main()
