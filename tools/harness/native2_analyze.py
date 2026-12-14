#!/usr/bin/env python3
"""Summarise cold.py runs: analyze.py <run-dir>... Frame times per phase, native stats, dark shots."""
import json, os, re, statistics, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common

STAT = re.compile(r"Native Vulkan stats \(frame (\d+)\):.*pipelines_new=(\d+) pipeline_ms=(\d+) pipeline_max_ms=(\d+) .*draws_dropped=(\d+) draws_deferred=(\d+)")


def frame_stats(d):
    if not d:
        return {}
    s = sorted(d)
    n = max(1, len(s) // 100)
    return {"n": len(d), "avg": round(statistics.mean(d), 2), "p99": round(s[int(len(s) * .99) - 1], 2),
            "low1": round(statistics.mean(s[-n:]), 2), "max": round(s[-1], 1),
            ">50ms": sum(x > 50 for x in d), ">100ms": sum(x > 100 for x in d)}


def luma(path):
    img = common.read_image(path)
    w, h, rgb = img
    vals = [sum(rgb[i:i + 3]) / 3 for i in range(0, len(rgb), 3 * 17)]
    return statistics.mean(vals)


for run in sys.argv[1:]:
    ev = json.load(open(f"{run}/events.json"))
    ft = [int(x) for x in open(f"{run}/frametimes.txt") if x.strip()]
    dt = [(b - a) / 1e6 for a, b in zip(ft, ft[1:])]
    marks = [(k, v["frame"]) for k, v in ev.items() if isinstance(v, dict)]
    print(f"== {run}  exit={ev.get('exit_code')} err={ev.get('error')}")
    print("   events", {k: (v['t'], v['frame']) for k, v in ev.items() if isinstance(v, dict)})
    for (a, fa), (b, fb) in zip(marks, marks[1:]):
        print(f"   {a:>7}->{b:<7}", frame_stats(dt[fa:fb]))
    print("   all          ", frame_stats(dt))
    rows = [tuple(map(int, m.groups())) for m in STAT.finditer(open(f"{run}/game.log", errors="replace").read())]
    if rows:
        tot = [sum(r[i] for r in rows) for i in range(1, 6)]
        print(f"   native windows={len(rows)} pipelines_new={tot[0]} pipeline_ms={tot[1]} dropped={tot[3]} deferred={tot[4]}")

        print("   windows with deferred/dropped:", [(r[0], r[4], r[5]) for r in rows if r[4] or r[5]])
    shots = sorted(f for f in os.listdir(f"{run}/shots") if f.endswith(".png"))
    lum = [(f, luma(f"{run}/shots/{f}")) for f in shots]
    dark = [f"{f.split('_')[1][:-4]}:{l:.1f}" for f, l in lum if l < 6]
    print(f"   shots={len(shots)} dark(<6)={len(dark)}: {' '.join(dark[:80])}")
    json.dump(lum, open(f"{run}/luma.json", "w"))
