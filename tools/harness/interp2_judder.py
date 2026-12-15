#!/usr/bin/env python3
"""INTERP2: judder of the player against the camera from interp2_shots.py rows.
interp2_judder.py <rows.json>...: per frame the player's camera-space position and screen position;
prints the world step, the camera-space step and the frame-to-frame change of the screen step."""
import json, statistics, sys

def mul(p, m):  # row vector times row-major 4x4
    return [sum(p[k] * m[k * 4 + j] for k in range(4)) for j in range(4)]

for path in sys.argv[1:]:
    rows = json.load(open(path))
    cam, scr, world = [], [], []
    for r in rows:
        c = mul(r["pos"] + [1.0], r["view"]); cam.append(c[:3])
        h = mul(c, r["proj"]); scr.append((640 + 640 * h[0] / h[3], 360 - 360 * h[1] / h[3]))
        world.append(r["pos"])
    d = lambda a, b: sum((x - y) ** 2 for x, y in zip(a, b)) ** .5
    ws = [d(a, b) for a, b in zip(world, world[1:])]
    cs = [[y - x for x, y in zip(a, b)] for a, b in zip(cam, cam[1:])]
    ss = [[y - x for x, y in zip(a, b)] for a, b in zip(scr, scr[1:])]
    cj = [d(a, b) for a, b in zip(cs, cs[1:])]   # change of camera-space step: 0 for even motion
    sj = [d(a, b) for a, b in zip(ss, ss[1:])]
    print(path)
    print("  world step m   :", " ".join(f"{x:.3f}" for x in ws[:40]))
    print("  cam-space step change m:", " ".join(f"{x:.3f}" for x in cj[:40]))
    print("  screen step change px  :", " ".join(f"{x:.2f}" for x in sj[:40]))
    print(f"  world step mean {statistics.mean(ws):.4f} sd {statistics.pstdev(ws):.4f}; cam-step change mean {statistics.mean(cj)*100:.2f} cm max {max(cj)*100:.2f} cm; "
          f"screen step change mean {statistics.mean(sj):.2f} px max {max(sj):.2f} px")
