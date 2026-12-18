#!/usr/bin/env python3
"""INTERP2: pose pop check from shots of a player standing still: mean pixel change of a crop around the
player between frames 1 apart (d1) and 2 apart (d2). Smooth animation: d2 > d1. A pose that flips
between two states every frame: d1 > d2.
interp2_pose.py <run-dir>..."""
import json, statistics, sys
from PIL import Image, ImageChops, ImageStat

def mul(p, m):
    return [sum(p[k] * m[k * 4 + j] for k in range(4)) for j in range(4)]

for dd in sys.argv[1:]:
    rows = json.load(open(f"{dd}/rows.json")) or json.load(open(f"{dd}/../m3/rows.json"))  # mode 0 logs no rows; same spot
    r0 = rows[0]; h = mul(mul(r0["pos"] + [1.0], r0["view"]), r0["proj"])
    crops = []
    for i in range(24):
        im = Image.open(f"{dd}/s{i:02d}.ppm").convert("L")
        x, y = im.width * (0.5 + 0.5 * h[0] / h[3]), im.height * (0.5 - 0.5 * h[1] / h[3])
        crops.append(im.crop((int(x - 150), int(y - 200), int(x + 150), int(y + 60))))
    diff = lambda a, b: ImageStat.Stat(ImageChops.difference(a, b)).mean[0]
    d1 = [diff(a, b) for a, b in zip(crops, crops[1:])]
    d2 = [diff(a, b) for a, b in zip(crops, crops[2:])]
    print(f"{dd}: d1 mean {statistics.mean(d1):.2f}  d2 mean {statistics.mean(d2):.2f}  d1: " + " ".join(f"{x:.1f}" for x in d1[:16]))
