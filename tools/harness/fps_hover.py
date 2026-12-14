#!/usr/bin/env python3
"""Lists who writes the player's controller velocity while it hangs in the air, at an exact frame rate.

  fps_hover.py <exe-dir> <out.json> <rate> [height=3] [frames=8] [fig=<dump>] [motion=true]

Lockstep at 30 Hz with game_step_scale = 30/rate (exact 1/rate steps). Puts the player `height` m above the
hub spawn, then steps one frame at a time and prints, per frame, the velocity (player +0xF4, +0x58) and each
write to it (host rip, guest lr). Symbolise rips with `nm` on the executable. Run under gamelock.sh.
"""
import json, struct, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fps_check  # noqa: E402
from fps_probe import POS, SPAWN  # noqa: E402


def main(exe_dir, out, rate, *kv):
    opts = dict(a.split("=", 1) for a in kv); rate = int(rate)
    if "fig" in opts: fps_check.FIGURE = Path(opts["fig"]).resolve()
    work = fps_check.ROOT / "out/probe"; work.mkdir(parents=True, exist_ok=True)
    proc, g, log = fps_check.launch(Path(exe_dir).resolve(), 30, {"extra": "--harness_lockstep=true --harness_fps=30"}, work, out)
    res = {"rate": rate, "frames": []}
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
            p0 = pos(); g("input up")
            for _ in range(8): g("step 4")
            g("resume"); p1 = pos(); g("input none")
            if sum((a - b) ** 2 for a, b in zip(p0, p1)) > 0.04: break
            if time.monotonic() - t0 > 600: raise RuntimeError("no control")
            time.sleep(1.0)
        g(f"set game_step_scale {30 / rate}"); g(f"set frame_rate_motion_fix {opts.get('motion', 'true')}")
        pl = g.player(); ctl = g.u32(pl + 0xF4)
        g(f"poke {pl + POS:x} " + struct.pack(">3f", SPAWN[0], SPAWN[1] + float(opts.get("height", 3)), SPAWN[2]).hex())
        g("step 1"); g(f"watch {ctl + 0x58:x} 12"); g("hits")
        for i in range(int(opts.get("frames", 8))):
            g("step 1")
            h = g("hits")
            f = {"i": i, "y": pos()[1], "v": struct.unpack(">3f", g.read(ctl + 0x58, 12)),
                 "hits": sorted({(x["rip"], x["lr"]) for x in h["hits"]})}
            res["frames"].append(f); print(f, flush=True)
        g("unwatch")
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
