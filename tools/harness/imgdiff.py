#!/usr/bin/env python3
"""Mean absolute pixel difference (0-255) between frames of the same name in two folders.

Usage: imgdiff.py <dir-a> <dir-b> [diff-out-dir]
With diff-out-dir, writes an amplified difference image per frame.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

a_dir, b_dir = Path(sys.argv[1]), Path(sys.argv[2])
out = Path(sys.argv[3]) if len(sys.argv) > 3 else None
if out:
    out.mkdir(parents=True, exist_ok=True)
for a in sorted(a_dir.glob("*.ppm")):
    b = b_dir / a.name
    if not b.exists():
        print(f"{a.name}: missing in {b_dir}")
        continue
    x = np.asarray(Image.open(a).convert("RGB"), dtype=np.int16)
    y = np.asarray(Image.open(b).convert("RGB"), dtype=np.int16)
    if x.shape != y.shape:
        print(f"{a.name}: size {x.shape} vs {y.shape}")
        continue
    d = np.abs(x - y)
    print(f"{a.name}: mean {d.mean():.2f}  pixels>16 {100 * (d.max(axis=2) > 16).mean():.1f}%")
    if out:
        Image.fromarray(np.clip(d * 4, 0, 255).astype(np.uint8)).save(out / (a.stem + ".png"))
