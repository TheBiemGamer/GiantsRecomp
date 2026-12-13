#!/usr/bin/env python3
"""Summarise a draw_log.txt (from the GFX1 probe patch, see patches/draw_log.patch) per guest frame.

  draw_order.py draw_log.txt [--from-frame N] [--hash 469D41 --hash CE647C]

Prints, for frames from N on: how many frames contain each hash, the draw index of its first and
last draw inside the frame, which hash comes first, and the most common frame structure (runs of
draws that share a render-target size and MSAA mode, with the copies between them).
"""
import argparse, collections


def frames_of(path):
    cur = []
    for line in open(path):
        t = line.split()
        # Indented lines are the GFXP per-draw details (depth, constants, textures).
        if not t or line.startswith(" "):
            continue
        if t[0] == "S":
            yield t[-1], cur
            cur = []
        else:
            cur.append(t)


def phases(frame):
    out, prev = [], None
    for t in frame:
        if t[0] == "C":
            key = ("copy", "depth" if t[2] == "4" else "color")
        else:
            key = ("draw", t[18], "msaa" + t[16], "pitch" + t[14])
        if key == prev:
            out[-1][1] += 1
        else:
            out.append([key, 1])
            prev = key
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("log")
    ap.add_argument("--from-frame", type=int, default=0)
    ap.add_argument("--hash", action="append", default=["469D41", "CE647C"])
    a = ap.parse_args()
    frames = [f for i, f in enumerate(frames_of(a.log)) if i >= a.from_frame]
    n = len(frames)
    print(f"frames analysed: {n}")
    first = {h: [] for h in a.hash}
    for _, fr in frames:
        draws = [t for t in fr if t[0] == "D"]
        for h in a.hash:
            idx = [i for i, t in enumerate(draws) if t[5].startswith(h)]
            first[h].append((idx[0], idx[-1], len(idx), len(draws)) if idx else None)
    for h in a.hash:
        have = [x for x in first[h] if x]
        print(f"{h}: in {len(have)}/{n} frames; draws per frame {collections.Counter(x[2] for x in have).most_common(3)}; "
              f"first draw index (min/median/max) {sorted(x[0] for x in have)[0]}/{sorted(x[0] for x in have)[len(have)//2]}/{sorted(x[0] for x in have)[-1]}"
              if have else f"{h}: never")
    if len(a.hash) >= 2:
        h1, h2 = a.hash[0], a.hash[1]
        both = [(x, y) for x, y in zip(first[h1], first[h2]) if x and y]
        print(f"{h1} before {h2} (first draws) in {sum(1 for x, y in both if x[0] < y[0])}/{len(both)} frames where both appear")
    sig = collections.Counter()
    example = {}
    for sz, fr in frames:
        p = phases(fr)
        # draw counts vary per frame; the shape of the frame does not
        s = tuple(k for k, _ in p)
        sig[s] += 1
        example.setdefault(s, p)
    print(f"distinct frame shapes: {len(sig)}; the three most common cover {sum(c for _, c in sig.most_common(3))}/{n}")
    for s, c in sig.most_common(1):
        print(f"most common shape ({c} frames), runs as 'draws x key':")
        for k, cnt in example[s]:
            print(f"  {cnt:4d} x {k}")


if __name__ == "__main__":
    main()
