#!/usr/bin/env python3
"""Side-by-side sheet of the same frames from several capture.py runs, one column per run.

  gfx3_sheet.py <out.png> <capture dir> [<capture dir> ...] [--width 480]
Rows are the frames all runs share; the column title is the run folder name.
"""
import argparse
import os

from PIL import Image, ImageDraw


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("out")
    p.add_argument("dirs", nargs="+")
    p.add_argument("--width", type=int, default=480)
    a = p.parse_args()
    names = sorted(set.intersection(*(
        {f for f in os.listdir(d) if f.startswith("f") and f.endswith(".png")} for d in a.dirs)))
    first = Image.open(os.path.join(a.dirs[0], names[0]))
    w, h = a.width, a.width * first.height // first.width
    sheet = Image.new("RGB", (w * len(a.dirs), 20 + h * len(names)), "black")
    draw = ImageDraw.Draw(sheet)
    for c, d in enumerate(a.dirs):
        draw.text((c * w + 4, 4), os.path.basename(os.path.normpath(d)), fill="white")
        for r, n in enumerate(names):
            sheet.paste(Image.open(os.path.join(d, n)).convert("RGB").resize((w, h), Image.LANCZOS),
                        (c * w, 20 + r * h))
    sheet.save(a.out)


if __name__ == "__main__":
    main()
