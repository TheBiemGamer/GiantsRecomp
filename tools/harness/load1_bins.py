#!/usr/bin/env python3
"""Per-bin summary of a load1_run.py timeline: load1_bins.py <run> [bin_s] [from_s] [to_s].

Columns: frames swapped, longest frame gap (ms), file read syscalls, MB read, CPU% of all threads.
"""
import csv
import os
import sys

run = sys.argv[1]
bin_s = float(sys.argv[2]) if len(sys.argv) > 2 else 1.0
lo = float(sys.argv[3]) if len(sys.argv) > 3 else 0
hi = float(sys.argv[4]) if len(sys.argv) > 4 else 1e9
rows = [r for r in csv.DictReader(open(os.path.join(run, "timeline.csv"))) if int(r["frame"]) >= 0]
bins = {}
prev = None
last_change = None
last_frame = None
for r in rows:
    t, f = float(r["t"]), int(r["frame"])
    b = bins.setdefault(int(t // bin_s), {"f0": f, "f1": f, "gap": 0, "io0": None, "io1": None,
                                          "c0": None, "c1": None})
    b["f1"] = f
    if prev is not None and f != prev:
        # Divide by frames advanced so a late poll does not count as one long frame.
        if last_change is not None:
            b["gap"] = max(b["gap"], (t - last_change) / (f - last_frame))
        last_change, last_frame = t, f
    prev = f
    if r["syscr"]:
        io = (int(r["syscr"]), int(r["rchar"]))
        b["io0"] = b["io0"] or io
        b["io1"] = io
    if r["cpu_total"]:
        c = (t, int(r["cpu_total"]))
        b["c0"] = b["c0"] or c
        b["c1"] = c
tick = os.sysconf("SC_CLK_TCK")
print(f"{'t':>6} {'frames':>6} {'maxgap':>6} {'reads':>6} {'MB':>7} {'cpu%':>5}")
for k in sorted(bins):
    t = k * bin_s
    if t < lo or t > hi:
        continue
    b = bins[k]
    reads = mb = cpu = 0
    if b["io0"]:
        reads = b["io1"][0] - b["io0"][0]
        mb = (b["io1"][1] - b["io0"][1]) / 1e6
    if b["c0"] and b["c1"][0] > b["c0"][0]:
        cpu = 100 * (b["c1"][1] - b["c0"][1]) / tick / (b["c1"][0] - b["c0"][0])
    print(f"{t:6.1f} {b['f1'] - b['f0']:6d} {b['gap'] * 1000:6.0f} {reads:6d} {mb:7.1f} {cpu:5.0f}")
