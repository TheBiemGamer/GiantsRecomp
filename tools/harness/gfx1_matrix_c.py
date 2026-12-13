#!/usr/bin/env python3
"""GFX1 item 1, second method: the same configs capped at 30 Hz, so the guest thread sleeps between
frames and its CPU use is real work (uncapped it also spins while it waits for the GPU).
CPU ms per frame = thread CPU% x 33.3 ms; GPU ms per frame = GPU busy% x 33.3 ms."""
import subprocess, sys, os
here = os.path.dirname(os.path.abspath(__file__))
walk = open(os.path.join(here, "gfx1_walk_30hz.txt")).read().strip()
for o in ("1280x720", "2560x1440"):
    for s in (1, 2, 3):
        subprocess.run([sys.executable, os.path.join(here, "gfx_run.py"), "--label", f"cap_s{s}_{o.split('x')[1]}p",
                        "--scale", str(s), "--out", o, "--limit", "30", "--seconds", "172", "--script", walk,
                        "--skip-frames", "4200", "--end-frame", "5100", "--timeout", "900"], check=False)
