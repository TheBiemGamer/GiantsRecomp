#!/usr/bin/env python3
"""Boot milestones and stutter of load1_run.py runs: load1_milestones.py <run> [<run> ...].

first_frame: first guest swap. title: first bright shot after the black legal screen (front end).
hud: first shot with the player health bar. load: spans reading over 20 MB/s.
long: frames over 50 ms in the 60 s after the HUD appears, and the worst frame.
"""
import csv
import os
import re
import statistics
import sys

from PIL import Image


def shots(run):
    d = os.path.join(run, "shots")
    for n in sorted(os.listdir(d)):
        yield float(n[:-4]), os.path.join(d, n)


def hud(path):
    im = Image.open(path).convert("RGB").crop((0, 144, 128, 180))
    return sum(1 for r, g, b in im.getdata() if g > 180 and r < 120 and b < 90) > 150


def bright(path):
    im = Image.open(path).convert("L")
    return sum(im.getdata()) / (im.size[0] * im.size[1]) > 40


def frames(run):
    return [(float(r["t"]), int(r["frame"]), r["rchar"])
            for r in csv.DictReader(open(os.path.join(run, "timeline.csv"))) if int(r["frame"]) >= 0]


def analyse(run):
    rows = frames(run)
    out = {"run": os.path.basename(run)}
    out["first_frame"] = next((t for t, f, _ in rows if f >= 1), None)
    fe = os.path.basename(run).startswith("fe")
    out["title"] = None
    out["hud"] = None
    for t, p in shots(run):
        if fe and out["title"] is None and t > 2 and bright(p):
            out["title"] = t
        if out["hud"] is None and hud(p):
            out["hud"] = t
            break
    # Read-rate spans over 20 MB/s, merged when closer than 1 s.
    spans, last = [], None
    for t, f, rc in rows:
        if not rc:
            continue
        rc = int(rc)
        if last and t - last[0] >= 0.25:
            rate = (rc - last[1]) / (t - last[0]) / 1e6
            if rate > 20:
                if spans and last[0] - spans[-1][1] < 1:
                    spans[-1][1] = t
                    spans[-1][2] += (rc - last[1]) / 1e6
                else:
                    spans.append([last[0], t, (rc - last[1]) / 1e6])
            last = (t, rc)
        elif not last:
            last = (t, rc)
    out["loads"] = " ".join(f"{a:.1f}-{b:.1f}s/{mb:.0f}MB" for a, b, mb in spans)
    if out["hud"] is not None:
        lo, hi = out["hud"], out["hud"] + 60
        gaps, lc, lf = [], None, None
        for t, f, _ in rows:
            if lf is None or f != lf:
                if lc is not None and lo <= t <= hi and f > lf:
                    gaps.append((t - lc) / (f - lf))
                lc, lf = t, f
        out["long"] = sum(1 for g in gaps if g > 0.05)
        out["worst_ms"] = round(max(gaps) * 1000) if gaps else None
        span = [(t, f) for t, f, _ in rows if lo <= t <= hi]
        out["fps"] = round((span[-1][1] - span[0][1]) / (span[-1][0] - span[0][0]), 1)
        out["after_hud_s"] = round(span[-1][0] - span[0][0])
    log = open(os.path.join(run, "log.txt"), errors="replace").read()
    m = re.search(r"Created (\d+) graphics pipelines from Vulkan storage", log)
    out["pipelines_stored"] = int(m.group(1)) if m else 0
    # Pipelines loaded from storage log the same line, so subtract them.
    out["pipelines_new"] = log.count("Creating graphics pipeline") - out["pipelines_stored"]
    return out


rows = [analyse(r) for r in sys.argv[1:]]
keys = ["run", "first_frame", "title", "hud", "after_hud_s", "long", "worst_ms", "fps", "pipelines_stored",
        "pipelines_new", "loads"]
print("\t".join(keys))
for r in rows:
    print("\t".join(str(r.get(k)) for k in keys))
groups = {}
for r in rows:
    groups.setdefault(re.sub(r"-\d+$", "", r["run"]), []).append(r)
for g, rs in groups.items():
    med = {k: statistics.median([r[k] for r in rs if r.get(k) is not None])
           for k in ["first_frame", "title", "hud", "long", "worst_ms", "fps", "pipelines_new"]
           if any(r.get(k) is not None for r in rs)}
    print(g, "median", med)
