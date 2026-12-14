#!/usr/bin/env python3
"""Mean pixel difference between capture.py runs on the pixels that stay still in the reference run:
static_diff.py <reference run> <run>... Animated content (waterfall, wind-blown plants, leaf
particles) follows a timer that also counts load frames, so a change in load time moves it; the
pixels that change between the reference run's own frames, grown by 4 pixels, are left out."""
import os
import sys

import numpy as np
from PIL import Image, ImageFilter


def load(d, f):
    return np.asarray(Image.open(os.path.join(d, f)).convert("RGB")).astype(float)


ref = sys.argv[1]
frames = sorted(f for f in os.listdir(ref) if f.endswith(".png"))
first = load(ref, frames[0])
moving = np.zeros(first.shape[:2], bool)
for f in frames[1:]:
    moving |= np.abs(load(ref, f) - first).max(2) > 4
grown = Image.fromarray((moving * 255).astype("uint8")).filter(ImageFilter.MaxFilter(9))
still = np.asarray(grown) == 0
print(f"still pixels: {still.mean():.3f}")
for other in sys.argv[2:]:
    cells = []
    for f in frames:
        d = np.abs(load(ref, f) - load(other, f)).mean(2)
        cells.append(f"{f} all {d.mean():.3f} still {d[still].mean():.3f}")
    print(other + ": " + "; ".join(cells))
