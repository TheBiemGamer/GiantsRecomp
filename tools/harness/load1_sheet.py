#!/usr/bin/env python3
"""Contact sheet of a load1_run.py shot folder: load1_sheet.py <run> [every_n] -> <run>/sheet.png."""
import os
import sys

from PIL import Image, ImageDraw

run = sys.argv[1]
step = int(sys.argv[2]) if len(sys.argv) > 2 else 1
names = sorted(os.listdir(os.path.join(run, "shots")))[::step]
cols, w, h = 8, 320, 180
sheet = Image.new("RGB", (cols * w, ((len(names) + cols - 1) // cols) * h))
for i, n in enumerate(names):
    im = Image.open(os.path.join(run, "shots", n)).convert("RGB").resize((w, h))
    ImageDraw.Draw(im).text((4, 4), n[:-4], fill=(255, 255, 0))
    sheet.paste(im, ((i % cols) * w, (i // cols) * h))
sheet.save(os.path.join(run, "sheet.png"))
