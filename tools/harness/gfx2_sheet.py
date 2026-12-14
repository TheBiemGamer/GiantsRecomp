#!/usr/bin/env python3
"""Crop sheet of a gfx2_matrix.sh run: each config's guest frame scaled to the window size (as the
presenter's bilinear scaling does), the same regions side by side, enlarged with nearest neighbour.

  gfx2_sheet.py out/gfx2/m1440 2560x1440 [--frame f004500] [--zoom 2]
Writes <dir>/sheet_<frame>.png. Regions are in 1280x720 coordinates of Level 213's idle view.
"""
import argparse
import os

from PIL import Image, ImageDraw

REGIONS = {"fence": (480, 60, 240, 160), "spyro": (560, 380, 160, 120),
           "rope": (380, 470, 260, 150), "rock": (790, 250, 200, 150)}
LABELS = {"A": "A console 1x", "B": "B console 2x", "C": "C native 1x", "D": "D native 2x"}


def main():
    p = argparse.ArgumentParser()
    p.add_argument("dir")
    p.add_argument("size")
    p.add_argument("--frame", default="f004500")
    p.add_argument("--zoom", type=int, default=2)
    p.add_argument("--configs", default="ABCD")
    a = p.parse_args()
    w, h = map(int, a.size.split("x"))
    f = w / 1280
    frames = {c: Image.open(os.path.join(a.dir, c, a.frame + ".png")).convert("RGB")
              .resize((w, h), Image.BILINEAR) for c in a.configs}
    cells = [(name, [frames[c].crop((round(x * f), round(y * f), round((x + cw) * f), round((y + ch) * f)))
                     for c in a.configs]) for name, (x, y, cw, ch) in REGIONS.items()]
    pad, top = 6, 22
    col_w = max(c.width for _, row in cells for c in row) * a.zoom
    sheet_h = top + sum(row[0].height * a.zoom + pad for _, row in cells)
    sheet = Image.new("RGB", (len(a.configs) * (col_w + pad), sheet_h), (40, 40, 40))
    d = ImageDraw.Draw(sheet)
    for i, c in enumerate(a.configs):
        d.text((i * (col_w + pad) + 4, 4), f"{LABELS[c]}  ({a.size})", fill=(255, 255, 0))
    y = top
    for name, row in cells:
        for i, img in enumerate(row):
            sheet.paste(img.resize((img.width * a.zoom, img.height * a.zoom), Image.NEAREST),
                        (i * (col_w + pad), y))
        y += row[0].height * a.zoom + pad
    out = os.path.join(a.dir, f"sheet_{a.frame}.png")
    sheet.save(out)
    print(out, sheet.size)


if __name__ == "__main__":
    main()
