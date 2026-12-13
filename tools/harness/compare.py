#!/usr/bin/env python3
"""Before/after check of two builds (or two option sets): captures the same frames from each with
capture.py, scores each frame by mean pixel difference and writes a side-by-side sheet.

Writes <out>/before/, <out>/after/, <out>/scores.json and <out>/sheet.png
(one row per frame: before | after | difference x4). Exits 1 if any frame is over the tolerance.

  compare.py --out out/cmp --before out/base/giantsrecompiled --after out/build/rel/giantsrecompiled
  compare.py --out out/cmp --after-extra "--anisotropic_override 0"
  compare.py --out out/cmp --dirs out/runA out/runB      # score two finished captures only
"""
import argparse
import json
import os
import sys

import capture
import common


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--out", required=True)
    p.add_argument("--before", default=common.BIN, help="Binary for the before run.")
    p.add_argument("--after", default=common.BIN, help="Binary for the after run.")
    p.add_argument("--before-extra", default="", help="Game options for the before run only.")
    p.add_argument("--after-extra", default="", help="Game options for the after run only.")
    p.add_argument("--dirs", nargs=2, metavar=("BEFORE", "AFTER"),
                   help="Compare two existing capture folders instead of running the game.")
    p.add_argument("--tolerance", type=float, default=0.5,
                   help="Largest mean pixel difference (0-255) that counts as the same frame.")
    p.add_argument("--panel-width", type=int, default=640, help="Width of each panel in the sheet.")
    a, rest = p.parse_known_args()  # Other options (--frames, --script, --free, ...) go to capture.py.
    out = os.path.abspath(a.out)
    os.makedirs(out, exist_ok=True)

    if a.dirs:
        before, after = a.dirs
    else:
        before, after = os.path.join(out, "before"), os.path.join(out, "after")
        for d, binary, extra in ((before, a.before, a.before_extra), (after, a.after, a.after_extra)):
            if capture.main(["--out", d, "--bin", binary, f"--extra={extra}", *rest]):
                print(f"capture into {d} did not finish; see {d}/log.txt")

    names = sorted(set(f for f in os.listdir(before) if f.endswith(".png"))
                   & set(f for f in os.listdir(after) if f.endswith(".png")))
    states = {}
    for side, d in (("before", before), ("after", after)):
        try:
            states[side] = {r.get("name", f"f{r['frame']:06d}.png"): r for r in json.load(open(os.path.join(d, "frames.json")))["frames"]}
        except (OSError, ValueError, KeyError):
            states[side] = {}
    scores, rows = [], []
    for n in names:
        ia, ib = common.read_png(os.path.join(before, n)), common.read_png(os.path.join(after, n))
        try:
            score = common.mean_diff(ia, ib)
        except ValueError:
            score = None  # Different sizes: a clear difference, no number.
        sa, sb = common.shrink(ia, a.panel_width), common.shrink(ib, a.panel_width)
        if sa[:2] != sb[:2]:
            sb = common.shrink(ib, sa[0])
        panels = [sa, sb] + ([common.diff_image(sa, sb)] if sa[:2] == sb[:2] else [])
        rows.append(common.side_by_side(panels))
        clocks = [states[s].get(n, {}).get("script_clock") for s in ("before", "after")]
        scores.append({"frame": n, "score": None if score is None else round(score, 3),
                       "same": score is not None and score <= a.tolerance, "script_clock": clocks})
        shown = "size differs" if score is None else f"{score:8.3f}"
        print(f"{n}  {shown}  {'same' if scores[-1]['same'] else 'DIFFERENT'}  clock {clocks[0]} / {clocks[1]}")
    if rows:
        common.write_png(os.path.join(out, "sheet.png"), *common.stack(rows))
    json.dump({"before": before, "after": after, "tolerance": a.tolerance, "frames": scores},
              open(os.path.join(out, "scores.json"), "w"), indent=1)
    same = sum(s["same"] for s in scores)
    print(f"{same}/{len(scores)} frames within {a.tolerance}; sheet: {os.path.join(out, 'sheet.png')}")
    return 0 if scores and same == len(scores) else 1


if __name__ == "__main__":
    sys.exit(main())
