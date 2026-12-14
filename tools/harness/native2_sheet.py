#!/usr/bin/env python3
"""Contact sheet of cold.py shots: sheet.py <shots-dir> <from_s> <to_s> <every_n> <cols> <out.png>"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common

d, a, b, every, cols, out = sys.argv[1], float(sys.argv[2]), float(sys.argv[3]), int(sys.argv[4]), int(sys.argv[5]), sys.argv[6]
files = [f for f in sorted(os.listdir(d)) if f.endswith(".png") and a <= float(f.split("_")[1][:-4]) <= b][::every]
imgs = [common.shrink(common.read_image(os.path.join(d, f)), 240) for f in files]
rows = [common.side_by_side(imgs[i:i + cols]) for i in range(0, len(imgs), cols)]
img = common.stack(rows)
common.write_png(out, *img)
print(out, len(files), "shots:", files[0], "..", files[-1])
