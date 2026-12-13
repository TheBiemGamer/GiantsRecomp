#!/usr/bin/env python3
"""GFX1 item 2: the same Level 213 frames under each AA option at 1440p, capped at 30 Hz so every
config reaches the same game moment. Saves guest output and final window images in
out/gfx1/shots/<label>/ (frames 3780 and 3781 while Spyro walks, 3900 at rest)."""
import subprocess, sys, os
here = os.path.dirname(os.path.abspath(__file__))
script = "none:125,right:2,up:1.5,none:30"
# label, scale, present_effect, swap_post_effect
cfgs = [("s1_bilinear", 1, "bilinear", "none"), ("s1_fxaa", 1, "bilinear", "fxaa"),
        ("s1_fxaa_extreme", 1, "bilinear", "fxaa_extreme"), ("s1_cas", 1, "cas", "none"),
        ("s1_fsr", 1, "fsr", "none"), ("s2_bilinear", 2, "bilinear", "none"),
        ("s2_fxaa", 2, "bilinear", "fxaa"), ("s3_bilinear", 3, "bilinear", "none")]
only = sys.argv[1:]
for label, s, eff, fx in cfgs:
    if only and label not in only:
        continue
    subprocess.run([sys.executable, os.path.join(here, "gfx_shots.py"), "--label", label, "--scale", str(s),
                    "--out", "2560x1440", "--effect", eff, "--fxaa", fx, "--limit", "30",
                    "--script", script, "--frames", "3780,3781,3900"], check=False)
