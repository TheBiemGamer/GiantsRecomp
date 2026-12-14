#!/usr/bin/env python3
"""Lists the code that writes the player's ground-controller velocity during a melee tap.

  fps_lunge_watch.py <exe-dir> <rate> <out.json> [key=value ...]   (keys as fps_check.py)

Write-watches controller +0x58..+0x63 (player +0xF4) while X is tapped for 0.1 s, then prints each
writer's host function (nm) with the guest lr and frame. Run it from the repository root under
gamelock.sh.
"""
import bisect, collections, json, math, struct, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fps_check import ROOT, launch  # noqa: E402
from fps_probe import POS, SPAWN  # noqa: E402


def symbols(exe):
    out = subprocess.run(["nm", "--defined-only", str(exe)], capture_output=True, text=True).stdout
    rows = sorted((int(a, 16), n) for a, t, n in (l.split()[:3] for l in out.splitlines() if len(l.split()) >= 3)
                  if t in "tTwW")
    return [r[0] for r in rows], [r[1] for r in rows]


def main(exe_dir, rate, out, opts):
    exe_dir = Path(exe_dir).resolve()
    work = ROOT / "out/probe"; work.mkdir(parents=True, exist_ok=True)
    proc, g, log = launch(exe_dir, rate, opts, work, out)
    res = {"rate": rate, "opts": opts, "taps": []}
    try:
        while True:
            try:
                if g.items(g.sets()[0]): break
            except Exception:
                pass
            time.sleep(0.5)
        pos = lambda a: struct.unpack(">3f", g.read(a + POS, 12))
        t0 = time.monotonic()
        while True:
            p0 = pos(g.player()); g("input up"); time.sleep(1.5); g("input none"); time.sleep(0.5)
            if math.dist(p0, pos(g.player())) > 0.2: break
            if time.monotonic() - t0 > 150: raise RuntimeError("no control")
            time.sleep(1.5)
        if "dump" in opts: g(f"dump {opts['dump']}")  # dump=<hex addr> <hex len> <path>
        for _ in range(2):
            pl = g.player(); ctl = g.u32(pl + 0xF4)
            g(f"poke {pl + POS:x} " + struct.pack(">3f", SPAWN[0], SPAWN[1] + 0.3, SPAWN[2]).hex())
            time.sleep(1.5)
            g("pause"); g(f"watch {ctl + 0x58:x} 12"); g("hits"); g("resume")
            g("input x"); time.sleep(0.1); g("input none"); time.sleep(0.7)
            g("pause"); hits = g("hits")["hits"]; g("unwatch"); g("resume")
            res["taps"].append(hits)
            time.sleep(1)
    except Exception as e:
        res["error"] = repr(e)
    finally:
        try: g("quit")
        except Exception: pass
        try: proc.wait(20)
        except Exception: proc.kill()
    json.dump(res, open(out, "w"))
    addrs, names = symbols(exe_dir / "giantsrecompiled")
    for hits in res["taps"]:
        frames = sorted({h["frame"] for h in hits})
        c = collections.Counter()
        for h in hits:
            i = bisect.bisect_right(addrs, int(h["rip"], 16)) - 1
            c[(names[i] if i >= 0 else "?", h["lr"])] += 1
        print(f"tap: {len(hits)} writes over {len(frames)} frames")
        for (n, lr), k in c.most_common(20): print(f"  {k:4d}  {n}  lr {lr}")
    print("done", out, res.get("error", "ok"))


if __name__ == "__main__":
    pos_args = [a for a in sys.argv[1:] if "=" not in a]
    main(pos_args[0], int(pos_args[1]), pos_args[2], dict(a.split("=", 1) for a in sys.argv[1:] if "=" in a))
