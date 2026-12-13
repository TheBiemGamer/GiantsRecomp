#!/usr/bin/env python3
"""Mean absolute pixel difference (0-255) between pairs of frames, after scaling both to the
smaller one's size. Usage: uw1_compare.py a.ppm b.ppm [a2.ppm b2.ppm ...]"""
import sys

import numpy as np
from PIL import Image

args = sys.argv[1:]
for a_path, b_path in zip(args[::2], args[1::2]):
    a = Image.open(a_path).convert("RGB")
    b = Image.open(b_path).convert("RGB")
    size = min(a.size, b.size, key=lambda s: s[0] * s[1])
    a = np.asarray(a.resize(size, Image.BILINEAR), dtype=np.int16)
    b = np.asarray(b.resize(size, Image.BILINEAR), dtype=np.int16)
    print(f"{np.abs(a - b).mean():6.2f}  {a_path}  {b_path}")
