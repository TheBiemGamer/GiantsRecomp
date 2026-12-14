#!/usr/bin/env python3
"""Prints the nickname and save sequence of each figure dump: figure_nick.py <file.dump>..."""
import hashlib, sys
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

KEY = b" Copyright (C) 2010 Activision. All Rights Reserved. "


def block(d, i):
    raw = d[i * 16:i * 16 + 16]
    if raw == bytes(16):
        return raw
    key = hashlib.md5(d[:0x20] + bytes([i]) + KEY).digest()
    dec = Cipher(algorithms.AES(key), modes.ECB()).decryptor()
    return dec.update(raw) + dec.finalize()


def area(d, start):
    return b"".join(block(d, start + i) for i in range(7))


def nick(d):
    # The newer of the two areas (0x08, 0x24) has the sequence byte one more than the other's.
    a, b = area(d, 0x08), area(d, 0x24)
    use = b if (a[9] + 1) & 0xFF == b[9] else a
    raw = use[0x20:0x30] + use[0x40:0x50]
    return raw.decode("utf-16-le", "replace").split("\0")[0], a[9], b[9]


for f in sys.argv[1:]:
    n, s0, s1 = nick(open(f, "rb").read())
    print(f"{f}: nickname {n!r} seq {s0}/{s1}")
