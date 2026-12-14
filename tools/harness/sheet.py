#!/usr/bin/env python3
"""Contact sheet of the .ppm frames in a folder, 5 per row at 320x180.

Usage: sheet.py <dir> <out.png>
"""
import sys
from pathlib import Path

from PIL import Image

frames = sorted(Path(sys.argv[1]).glob("*.ppm"))
sheet = Image.new("RGB", (320 * 5, 180 * ((len(frames) + 4) // 5)))
for i, f in enumerate(frames):
    sheet.paste(Image.open(f).convert("RGB").resize((320, 180)), ((i % 5) * 320, (i // 5) * 180))
sheet.save(sys.argv[2])
