#!/usr/bin/env python3
"""Samples the player's movement controller (player +0xF4) and the script velocity during an X tap, at each rate.

  fps_lunge_velocity.py <exe-dir> <out.json> <rate>[,<rate>...] [fix=true] [step_scale=1]
"""
import json, struct, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fps_check import launch, ROOT  # noqa: E402
from fps_probe import POS, SPAWN, TIMER  # noqa: E402


def main(exe_dir, out, rates, *kv):
    opts = dict(a.split("=", 1) for a in kv)
    rates = [int(r) for r in rates.split(",")]
    exe_dir = Path(exe_dir).resolve(); work = ROOT / "out/probe"; work.mkdir(parents=True, exist_ok=True)
    proc, g, log = launch(exe_dir, rates[0], opts, work, out)
    res = {"runs": []}
    try:
        while True:
            try:
                if g.items(g.sets()[0]): break
            except Exception:
                pass
            time.sleep(0.5)
        ch = g.find("CutsceneHandler")
        pos = lambda: struct.unpack(">3f", g.read(g.player() + POS, 12))
        t0 = time.monotonic()
        while True:
            p0 = pos(); g("input up"); time.sleep(1.5); p1 = pos(); g("input none"); time.sleep(0.5)
            if sum((a - b) ** 2 for a, b in zip(p0, p1)) > 0.04: break
            if time.monotonic() - t0 > 150: raise RuntimeError("no control")
        pl = g.player(); ctl = g.u32(pl + 0xF4)
        if "step_scale" in opts: g(f"set game_step_scale {opts['step_scale']}")
        for rate in rates:
            g(f"set frame_rate_limit {rate}"); time.sleep(1)
            for rep in range(2):
                g(f"poke {pl + POS:x} " + struct.pack(">3f", SPAWN[0], SPAWN[1] + 0.3, SPAWN[2]).hex()); time.sleep(2)
                s = []; t0 = time.monotonic(); g("input x"); rel = False
                hold = 0.1 / float(opts.get("step_scale", 1))
                while time.monotonic() - t0 < 1.5 / float(opts.get("step_scale", 1)):
                    if not rel and time.monotonic() - t0 >= hold: g("input none"); rel = True
                    c = g.read(ctl, 0x100); v = g.read(pl + 0x5550, 0x20)
                    s.append([time.monotonic() - t0, struct.unpack(">f", g.read(ch + TIMER, 4))[0], *pos(),
                              c.hex(), v.hex()])
                res["runs"].append({"rate": rate, "s": s})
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
