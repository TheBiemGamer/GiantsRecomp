#!/usr/bin/env python3
"""Side-by-side crop sheet: one row per crop region, one column per image.

  crop_sheet.py --out sheet.png --zoom 4 \
      --region foliage=1200,500,160,100 --region outline=900,600,160,100 \
      bilinear=a_win.png fxaa=b_win.png cas=c_win.png

Regions are x,y,w,h in the pixels of the images (all images must have the same size). Crops are
enlarged with nearest-neighbour so single pixels stay visible.
"""
import argparse
from PIL import Image, ImageDraw


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--zoom", type=int, default=4)
    ap.add_argument("--region", action="append", required=True, help="name=x,y,w,h")
    ap.add_argument("images", nargs="+", help="label=path.(png|ppm)")
    a = ap.parse_args()

    imgs = []
    for item in a.images:
        label, path = item.split("=", 1)
        imgs.append((label, Image.open(path).convert("RGB")))
    regions = []
    for r in a.region:
        name, box = r.split("=", 1)
        x, y, w, h = (int(v) for v in box.split(","))
        regions.append((name, (x, y, x + w, y + h)))

    z, pad, head = a.zoom, 6, 22
    cw = max(b[2] - b[0] for _, b in regions) * z
    ch = max(b[3] - b[1] for _, b in regions) * z
    sheet = Image.new("RGB", (len(imgs) * (cw + pad) + pad, len(regions) * (ch + head + pad) + pad), (24, 24, 24))
    d = ImageDraw.Draw(sheet)
    for ri, (name, box) in enumerate(regions):
        for ci, (label, im) in enumerate(imgs):
            crop = im.crop(box).resize(((box[2] - box[0]) * z, (box[3] - box[1]) * z), Image.NEAREST)
            x = pad + ci * (cw + pad)
            y = pad + ri * (ch + head + pad)
            d.text((x, y + 4), f"{name} | {label}", fill=(255, 255, 255))
            sheet.paste(crop, (x, y + head))
    sheet.save(a.out)
    print(a.out, sheet.size)


if __name__ == "__main__":
    main()
