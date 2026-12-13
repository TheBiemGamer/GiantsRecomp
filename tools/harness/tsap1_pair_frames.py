#!/usr/bin/env python3
"""Pairs frames from runs whose timing differs: for each other run, finds the frame closest in
structure (edges, so a brightness change doesn't steer the match) to one of the reference run's
frames, and prints both frames' mean brightness. Needs Pillow.

Usage: tsap1_pair_frames.py <reference-glob> <other-glob> [other-glob ...]
"""
import glob
import sys

from PIL import Image, ImageChops, ImageFilter, ImageStat


def load(path):
    gray = Image.open(path).convert("L").resize((320, 180))
    return gray, gray.filter(ImageFilter.FIND_EDGES)


def main(args):
    # Black frames (loads, fades) have no edges and would match anything.
    ref = {p: f for p in sorted(glob.glob(args[0])) if ImageStat.Stat((f := load(p))[0]).mean[0] > 20}
    for pattern in args[1:]:
        best = None
        for path in sorted(glob.glob(pattern)):
            gray, edges = load(path)
            if ImageStat.Stat(gray).mean[0] <= 20:
                continue
            for rpath, (_, redges) in ref.items():
                d = ImageStat.Stat(ImageChops.difference(edges, redges)).mean[0]
                if best is None or d < best[0]:
                    best = (d, rpath, path)
        d, rpath, path = best
        rb = ImageStat.Stat(ref[rpath][0]).mean[0]
        ob = ImageStat.Stat(load(path)[0]).mean[0]
        print(f"{rpath} {rb:.1f} | {path} {ob:.1f} | edge diff {d:.2f}")


if __name__ == "__main__":
    main(sys.argv[1:])
