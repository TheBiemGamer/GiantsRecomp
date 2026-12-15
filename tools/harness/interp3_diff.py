#!/usr/bin/env python3
"""INTERP3: differences between two interp3_state.py runs at each checkpoint.
interp3_diff.py <run-a> <run-b> [top]
Prints, per checkpoint: actors whose position or info/game-actor bytes differ (by offset), the RNG
state, and the 64 KiB pages of guest memory with the most differing bytes."""
import glob, json, os, sys
import numpy as np

a, b = sys.argv[1], sys.argv[2]
top = int(sys.argv[3]) if len(sys.argv) > 3 else 20
for ja in sorted(glob.glob(os.path.join(a, "cp*.json"))):
    cp = os.path.basename(ja)[:-5]
    A, B = json.load(open(ja)), json.load(open(os.path.join(b, cp + ".json")))
    print(f"== {cp} frame {A['frame']} / {B['frame']}: actors {len(A['actors'])} / {len(B['actors'])}")
    bi = {x["info"]: x for x in B["actors"]}
    for x in A["actors"]:
        y = bi.get(x["info"])
        if y is None: print(f"  only in a: {x['name']} {x['info']:08X}"); continue
        dp = max(abs(p - q) for p, q in zip(x["pos"], y["pos"]))
        offs = {}
        for k in ("info_hex", "ga_hex"):
            u, w = bytes.fromhex(x[k]), bytes.fromhex(y[k])
            d = [i for i in range(min(len(u), len(w))) if u[i] != w[i]]
            if d: offs[k[:-4]] = sorted({i & ~3 for i in d})
        if dp > 0 or offs:
            print(f"  {x['name']} {x['info']:08X} pos diff {dp:.5f} " +
                  " ".join(f"{k}+[{','.join(f'{o:X}' for o in v[:16])}{'...' if len(v) > 16 else ''}]" for k, v in offs.items()))
    for x in B["actors"]:
        if x["info"] not in {y["info"] for y in A["actors"]}: print(f"  only in b: {x['name']} {x['info']:08X}")
    for fa in sorted(glob.glob(os.path.join(a, cp + "_*.bin"))):
        base = int(fa.rsplit("_", 1)[1][:-4], 16)
        ma = np.memmap(fa, np.uint8, "r"); mb = np.memmap(os.path.join(b, os.path.basename(fa)), np.uint8, "r")
        n = min(len(ma), len(mb)) // 0x10000 * 0x10000
        per = np.zeros(n // 0x10000, np.int64)
        for s in range(0, n, 1 << 26):
            e = min(n, s + (1 << 26))
            per[s // 0x10000:e // 0x10000] = (ma[s:e] != mb[s:e]).reshape(-1, 0x10000).sum(1)
        idx = np.argsort(-per)[:top]
        print(f"  region {base:08X}: {int(per.sum())} bytes differ in {int((per > 0).sum())} pages")
        for i in idx:
            if per[i]: print(f"    {base + i * 0x10000:08X} {int(per[i])}")
