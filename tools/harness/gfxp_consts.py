#!/usr/bin/env python3
"""Non-zero constants of one pixel shader from a --capture_shader_constants file:
gfxp_consts.py <consts.txt> <ps hash prefix> [vs|ps|fetch ...]. Prints the first captured draw."""
import sys
path, h = sys.argv[1], sys.argv[2].upper()
kinds = sys.argv[3:] or ["ps"]
on = False
for line in open(path):
    if line.startswith("draw "):
        if on:
            break
        on = line.split()[5].startswith(h)
        if on:
            print(line.strip())
        continue
    if not on:
        continue
    p = line.split()
    if p[0] in kinds and p[0] != "fetch" and any(float(v) != 0 for v in p[2:]):
        print(" ", line.strip())
    elif p[0] == "fetch" and "fetch" in kinds and any(int(v, 16) for v in p[2:]):
        print(" ", line.strip())
