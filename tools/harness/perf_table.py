#!/usr/bin/env python3
"""Table of the summary.json files that gfx_run.py wrote: perf_table.py out/gfx1/perf_*"""
import json, sys, os
rows = []
for d in sys.argv[1:]:
    p = os.path.join(d, "summary.json")
    if not os.path.exists(p):
        continue
    s = json.load(open(p))
    f, l = s.get("frames"), s.get("load")
    if not f:
        continue
    th = {t["name"].split(" (")[0].strip(): t["cpu_pct"] for t in (l or {}).get("top_threads", [])}
    rows.append((s["label"], f["frames"], f["mean_ms"], f["median_ms"], f["p99_ms"], f["one_pct_low_fps"],
                 (l or {}).get("gpu_busy_mean_pct"), th.get("Main XThread", 0), th.get("GPU Commands", 0),
                 (l or {}).get("other_cpu_pressure_avg10_mean")))
print(f"{'run':24} {'frames':>6} {'mean':>6} {'med':>6} {'p99':>6} {'1%low':>6} {'gpu%':>5} {'guestCPU%':>9} {'gpuCmdCPU%':>10} {'psi':>5}")
for r in rows:
    print(f"{r[0]:24} {r[1]:6d} {r[2]:6.2f} {r[3]:6.2f} {r[4]:6.2f} {r[5]:6.1f} {r[6] or 0:5.0f} {r[7]:9.0f} {r[8]:10.0f} {r[9] or 0:5.1f}")
