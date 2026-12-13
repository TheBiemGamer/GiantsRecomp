#!/usr/bin/env python3
"""Offline reader for guest memory dumps written by the harness `dump` command (file offset = address - base)."""
import mmap, os, re, struct, sys


class Mem:
    def __init__(self, *dumps):
        """dumps: (base_address, path) pairs."""
        self.parts = []
        for base, path in dumps:
            f = open(path, "rb")
            self.parts.append((base, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)))

    def _part(self, a, n=1):
        for base, m in self.parts:
            if base <= a and a + n <= base + len(m):
                return base, m
        return None, None

    def read(self, a, n):
        base, m = self._part(a, n)
        return None if m is None else m[a - base:a - base + n]

    def u32(self, a):
        b = self.read(a, 4)
        return None if b is None else struct.unpack(">I", b)[0]

    def f32(self, a):
        b = self.read(a, 4)
        return None if b is None else struct.unpack(">f", b)[0]

    def cstr(self, a, n=128):
        b = self.read(a, n)
        return None if b is None else b.split(b"\0")[0].decode("latin1")

    def find_all(self, needle, align=1):
        for base, m in self.parts:
            i = m.find(needle)
            while i >= 0:
                if (base + i) % align == 0:
                    yield base + i
                i = m.find(needle, i + 1)

    def refs(self, target):
        """Aligned big-endian words equal to target."""
        return list(self.find_all(struct.pack(">I", target), 4))

    def objects_named(self, name):
        """Objects whose +8 points at the C string `name` (the igObject name field)."""
        out = []
        for s in self.find_all(name.encode() + b"\0"):
            for r in self.refs(s):
                out.append(r - 8)
        return out
