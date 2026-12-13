#!/usr/bin/env python3
"""Counts attack presses the game takes: taps X for a number of frames, again and again, and counts
the taps after which the player moved (Spyro's attack moves him about 2-6 m).

  fps_press.py <exe-dir> <rate> <out.json> <frames,...> <taps> [key=value ...]

Keys as fps_check.py (tick30, step, fix, res). Run from the repository root under gamelock.sh.
"""
import json, math, os, struct, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fps_check import ROOT, launch  # noqa: E402
from fps_probe import POS, SPAWN  # noqa: E402


def main(exe_dir, rate, out, frames, taps, opts):
    work = ROOT / "out/probe"; work.mkdir(parents=True, exist_ok=True)
    proc, g, _ = launch(Path(exe_dir).resolve(), rate, opts, work, out)
    res = {"rate": rate, "opts": opts, "taps": {}}
    try:
        while True:
            try:
                if g.items(g.sets()[0]): break
            except Exception:
                pass
            time.sleep(0.5)
        pos = lambda: struct.unpack(">3f", g.read(g.player() + POS, 12))
        t0 = time.monotonic()
        while True:  # control starts when the intro ends
            p0 = pos(); g("input up"); time.sleep(1.5); p1 = pos(); g("input none"); time.sleep(0.5)
            if math.dist(p0, p1) > 0.2: break
            if time.monotonic() - t0 > 150: raise RuntimeError("no control")
            time.sleep(1.5)
        step = float(opts.get("step", "1"))
        if step != 1: g(f"set game_step_scale {step}")
        for n in frames:
            moved = []
            for _ in range(taps):
                g("input none")
                g(f"poke {g.player() + POS:x} " + struct.pack(">3f", SPAWN[0], SPAWN[1] + 0.3, SPAWN[2]).hex())
                time.sleep(1.2 / step)
                p0 = pos(); g(f"input x {n}"); time.sleep(1.2 / step)
                moved.append(math.dist(p0, pos()))
            res["taps"][n] = moved
            print(f"frames={n} taken={sum(m > 0.5 for m in moved)}/{taps}", flush=True)
    except Exception as e:
        res["error"] = repr(e)
    finally:
        try: g("quit")
        except Exception: pass
        try: proc.wait(20)
        except Exception: os.killpg(proc.pid, 9)
    json.dump(res, open(out, "w")); print("done", out, res.get("error", "ok"))


if __name__ == "__main__":
    pos = [a for a in sys.argv[1:] if "=" not in a]
    main(pos[0], int(pos[1]), pos[2], [int(x) for x in pos[3].split(",")], int(pos[4]),
         dict(a.split("=", 1) for a in sys.argv[1:] if "=" in a))
