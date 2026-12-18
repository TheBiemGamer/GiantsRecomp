#!/usr/bin/env python3
"""INTERP2: strip of shots cropped around the player's drawn position, one row per run.
interp2_strip.py <out.png> <first> <count> <run-dir>... (run dirs from interp2_shots.py: rows.json, sNN.ppm)
Mode 0 runs log no rows; their crops are centred on the screen, where the camera keeps the player."""
import json, sys
from PIL import Image, ImageDraw

def mul(p, m):
    return [sum(p[k] * m[k * 4 + j] for k in range(4)) for j in range(4)]

out, first, count, dirs = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4:]
cw, ch, sc = 360, 300, 0.6
W, H = int(cw * sc), int(ch * sc)
s = Image.new("RGB", (count * W, len(dirs) * (H + 18)), "black"); d = ImageDraw.Draw(s)
for r, dd in enumerate(dirs):
    rows = json.load(open(f"{dd}/rows.json"))
    d.text((4, r * (H + 18) + 3), dd, fill="white")
    for i in range(count):
        im = Image.open(f"{dd}/s{first + i:02d}.ppm")
        if rows:
            row = rows[first + i]
            h = mul(mul(row["pos"] + [1.0], row["view"]), row["proj"])
            x, y = im.width * (0.5 + 0.5 * h[0] / h[3]), im.height * (0.5 - 0.5 * h[1] / h[3])
        else:
            x, y = im.width * 0.48, im.height * 0.62
        x0, y0 = int(x - cw / 2), int(y - ch * 0.7)
        s.paste(im.crop((x0, y0, x0 + cw, y0 + ch)).resize((W, H)), (i * W, r * (H + 18) + 18))
s.save(out)
