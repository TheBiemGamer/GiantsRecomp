#!/usr/bin/env python3
"""Mean absolute pixel difference between two binary PPM (P6) frames, as 0-255 and as a percent.

Usage: frame_diff.py a.ppm b.ppm [more pairs ...]
"""
import sys


def read_ppm(path):
    with open(path, "rb") as f:
        data = f.read()
    fields, pos = [], 0
    while len(fields) < 4:
        while data[pos:pos + 1].isspace():
            pos += 1
        if data[pos:pos + 1] == b"#":
            pos = data.index(b"\n", pos)
            continue
        end = pos
        while not data[end:end + 1].isspace():
            end += 1
        fields.append(data[pos:end])
        pos = end
    if fields[0] != b"P6" or fields[3] != b"255":
        raise ValueError(f"{path}: only 8-bit P6 is supported")
    w, h = int(fields[1]), int(fields[2])
    pixels = data[pos + 1:pos + 1 + w * h * 3]
    if len(pixels) != w * h * 3:
        raise ValueError(f"{path}: truncated")
    return w, h, pixels


def main(paths):
    if not paths or len(paths) % 2:
        sys.exit(__doc__)
    for a, b in zip(paths[::2], paths[1::2]):
        wa, ha, pa = read_ppm(a)
        wb, hb, pb = read_ppm(b)
        if (wa, ha) != (wb, hb):
            print(f"{a} {b}: size differs ({wa}x{ha} vs {wb}x{hb})")
            continue
        mean = sum(abs(x - y) for x, y in zip(pa, pb)) / len(pa)
        print(f"{a} {b}: mean {mean:.3f} ({mean / 2.55:.2f}%)")


if __name__ == "__main__":
    main(sys.argv[1:])
