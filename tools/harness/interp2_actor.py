#!/usr/bin/env python3
"""INTERP2: judder of one actor against the camera, from interp2_shots.py rows.
interp2_actor.py <name-prefix | player> <rows.json>...   (INTERP_SKIP=<n> drops the first n frames)
Picks the actor with that name prefix that travels farthest in its longest run of frames (or the player). Per frame:
the actor's camera-space position c. Step change = |c[i+1] - 2c[i] + c[i-1]| (0 for even motion; a 30 Hz
stair-step gives the full tick step). Jitter = the part of the step change that flips sign every frame,
|a[i] - (a[i-1] + a[i+1]) / 2| with a the step change vector: 0 for smooth acceleration too."""
import json, statistics, sys

def mul(p, m):
    return [sum(p[k] * m[k * 4 + j] for k in range(4)) for j in range(4)]

def runs(rows, key):
    best, cur = [], []
    for r in rows:
        p = r["pos"] if key == "player" else r["actors"].get(key)
        if p is None: best, cur = max(best, cur, key=len), []
        else: cur.append((p, r))
    return max(best, cur, key=len)

pre = sys.argv[1]
for path in sys.argv[2:]:
    rows = json.load(open(path))
    keys = ["player"] if pre == "player" else sorted({k for r in rows for k in r["actors"] if k.startswith(pre)})
    if not keys: print(path, "no actor", pre); continue
    rows = rows[int(__import__("os").environ.get("INTERP_SKIP", "0")):]
    dist = lambda run: sum(sum((x - y) ** 2 for x, y in zip(a[0], b[0])) ** .5 for a, b in zip(run, run[1:]))
    key = max(keys, key=lambda k: dist(runs(rows, k)) if len(runs(rows, k)) > 12 else 0)
    pts = runs(rows, key)
    cam, world, on = [], [], 0
    for p, r in pts:
        c = mul(p + [1.0], r["view"]); cam.append(c[:3]); world.append(p)
        h = mul(c, r["proj"])
        on += h[3] > 0 and abs(h[0] / h[3]) <= 1 and abs(h[1] / h[3]) <= 1
    sub = lambda a, b: [x - y for x, y in zip(a, b)]
    n = lambda v: sum(x * x for x in v) ** .5
    ws = [n(sub(b, a)) for a, b in zip(world, world[1:])]
    acc = [sub(sub(c, b), sub(b, a)) for a, b, c in zip(cam, cam[1:], cam[2:])]
    jit = [n(sub(b, [(x + y) / 2 for x, y in zip(a, c)])) for a, b, c in zip(acc, acc[1:], acc[2:])]
    print(f"{path} {key} frames {len(world)} on screen {on}")
    print("  world step m      :", " ".join(f"{x:.3f}" for x in ws[:30]))
    print("  step change cm    :", " ".join(f"{n(x) * 100:.1f}" for x in acc[:30]))
    if jit:
        print(f"  world step mean {statistics.mean(ws):.3f} m; step change mean {statistics.mean(map(n, acc)) * 100:.2f} cm; "
              f"jitter mean {statistics.mean(jit) * 100:.2f} cm p90 {sorted(jit)[int(.9 * len(jit))] * 100:.2f} cm max {max(jit) * 100:.2f} cm")
