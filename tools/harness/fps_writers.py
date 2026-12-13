#!/usr/bin/env python3
"""Lists which recompiled functions write a guest range while the player taps a button, one tick at a time.

  fps_writers.py <exe-dir> <out.json> <button> <ticks> <spec>...

spec = player:<off>:<len> (offset into the player actor), ptr:<off>:<sub>:<len> (the struct the player's u32 at
<off> points to) or abs:<hex>:<len>. Run under gamelock.sh. Symbolise the rips with `nm -C` on the executable.
"""
import json, struct, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fps_check import launch, ROOT  # noqa: E402
from fps_probe import POS, SPAWN  # noqa: E402


def main(exe_dir, out, button, ticks, *specs):
    exe_dir = Path(exe_dir).resolve(); work = ROOT / "out/probe"; work.mkdir(parents=True, exist_ok=True)
    proc, g, log = launch(exe_dir, 30, {"fix": "true"}, work, out)
    res = {"ticks": []}
    try:
        while True:
            try:
                if g.items(g.sets()[0]): break
            except Exception:
                pass
            time.sleep(0.5)
        pos = lambda: struct.unpack(">3f", g.read(g.player() + POS, 12))
        t0 = time.monotonic()
        while True:
            p0 = pos(); g("input up"); time.sleep(1.5); p1 = pos(); g("input none"); time.sleep(0.5)
            if sum((a - b) ** 2 for a, b in zip(p0, p1)) > 0.04: break
            if time.monotonic() - t0 > 150: raise RuntimeError("no control")
        pl = g.player()
        g(f"poke {pl + POS:x} " + struct.pack(">3f", SPAWN[0], SPAWN[1] + 0.3, SPAWN[2]).hex()); time.sleep(2)
        g("pause")
        for s in specs:
            k, *a = s.split(":")
            if k == "player": addr, n = pl + int(a[0], 0), int(a[1], 0)
            elif k == "ptr": addr, n = g.u32(pl + int(a[0], 0)) + int(a[1], 0), int(a[2], 0)
            else: addr, n = int(a[0], 16), int(a[1], 0)
            g(f"watch {addr:x} {n}"); res.setdefault("ranges", []).append([s, addr, n])
        g("hits")
        for i in range(int(ticks)):
            if i == 2: g(f"input {button}")
            if i == 5: g("input none")
            g("step 1")
            h = g("hits")
            res["ticks"].append({"i": i, "pos": pos(), "total": h["total"],
                                 "hits": sorted({(x["rip"], x["addr"]) for x in h["hits"]})})
        g("unwatch"); g("resume")
    except Exception as e:
        res["error"] = repr(e)
    finally:
        try: g("quit")
        except Exception: pass
        try: proc.wait(20)
        except Exception: proc.kill()
    json.dump(res, open(out, "w")); print("done", out, res.get("error", "ok"))


if __name__ == "__main__":
    main(*sys.argv[1:])
