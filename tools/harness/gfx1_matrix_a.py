#!/usr/bin/env python3
"""GFX1 item 1: frame time per resolution_scale and output size, uncapped, in Level 213 gameplay.

Runs every config REPS times (second pass in reverse order so a slow stretch of the machine does
not hit one config only), one run per lock hold. Results land in out/gfx1/perf_*/summary.json.
"""
import subprocess, sys, os
here = os.path.dirname(os.path.abspath(__file__))
walk = open(os.path.join(here, "gfx1_walk.txt")).read().strip()
cfgs = [(s, o) for o in ("1280x720", "2560x1440") for s in (1, 2, 3)]
reps = int(sys.argv[1]) if len(sys.argv) > 1 else 2
for r in range(reps):
    for s, o in (cfgs if r % 2 == 0 else cfgs[::-1]):
        label = f"perf_s{s}_{o.split('x')[1]}p_r{r + 1}"
        subprocess.run([sys.executable, os.path.join(here, "gfx_run.py"), "--label", label, "--scale", str(s),
                        "--out", o, "--seconds", "331", "--script", walk, "--shots", "329:end",
                        "--skip-frames", "8500", "--end-frame", "9800", "--timeout", "900"], check=False)
