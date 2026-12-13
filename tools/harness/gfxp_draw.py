#!/usr/bin/env python3
"""Prints every draw of one pixel shader from an extended draw log with its state, textures and
constants: gfxp_draw.py <draw_log.txt> <ps hash prefix> [max draws] [p|v|pv]."""
import sys
path, h = sys.argv[1], sys.argv[2].upper()
cap = int(sys.argv[3]) if len(sys.argv) > 3 else 2
kinds = sys.argv[4] if len(sys.argv) > 4 else "p"
n, on = 0, False
for line in open(path, errors="replace"):
    if line.startswith(("D ", "C ", "S ")):
        if on:
            n += 1
            if n >= cap:
                break
        on = line.startswith("D ") and line.split()[5].startswith(h)
        if on:
            print(line.rstrip())
    elif on and (not line.startswith("  K") or line[4] in kinds):
        print(line.rstrip())
