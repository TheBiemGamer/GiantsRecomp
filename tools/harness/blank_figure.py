#!/usr/bin/env python3
"""Writes a blank 1024-byte figure dump for a toy id, as the figure library creates one.

  blank_figure.py <toy-id> <out.dump> [variant]

Toy ids are the character file numbers (005 = Terrafin, 112 = Tree Rex). The game sees a new, unowned figure.
"""
import struct, sys, zlib


def crc16(data):
    c = 0xFFFF
    for b in data:
        c ^= b << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021) & 0xFFFF if c & 0x8000 else (c << 1) & 0xFFFF
    return c


def blank(toy, variant=0):
    d = bytearray(1024)
    serial = struct.pack("<I", zlib.crc32(b"blank%d" % toy))
    d[0:4] = serial
    d[4] = serial[0] ^ serial[1] ^ serial[2] ^ serial[3]
    d[5:8] = b"\x81\x01\x0f"
    struct.pack_into("<H", d, 0x10, toy)
    struct.pack_into("<H", d, 0x1C, variant)
    struct.pack_into("<H", d, 0x1E, crc16(d[:0x1E]))
    for sector in range(16):  # sector trailer access bits
        d[sector * 64 + 0x36:sector * 64 + 0x3A] = b"\x0f\x0f\x0f\x69" if sector == 0 else b"\x7f\x0f\x08\x69"
    return bytes(d)


if __name__ == "__main__":
    assert crc16(b"123456789") == 0x29B1  # CRC-16/CCITT-FALSE check value
    open(sys.argv[2], "wb").write(blank(int(sys.argv[1]), int(sys.argv[3]) if len(sys.argv) > 3 else 0))
