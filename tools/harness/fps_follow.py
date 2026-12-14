#!/usr/bin/env python3
"""Samples the gameplay camera's follow actors while the player walks 2 s and stops.

  fps_follow.py <exe-dir> <rate> <out.json> [key=value ...]   (keys as fps_check.py)

Prints, per 0.1 s after the release, the distance of the player, each Generic_FollowActor (the
camera script's intent, velocity and camera targets) and the eye from their final positions.
Run it from the repository root under gamelock.sh.
"""
import json, math, re, struct, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fps_check import ROOT, eye, launch  # noqa: E402
from fps_probe import POS, SPAWN, NAME  # noqa: E402


def main(exe_dir, rate, out, opts):
    exe_dir = Path(exe_dir).resolve()
    work = ROOT / "out/probe"; work.mkdir(parents=True, exist_ok=True)
    proc, g, log = launch(exe_dir, rate, opts, work, out)
    res = {"rate": rate, "opts": opts, "runs": []}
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
        step = float(opts.get("step", "1"))
        if step != 1: g(f"set game_step_scale {step}")
        followers = [a for lst in g.sets()[:2] for a in g.items(lst)
                     if g.read(g.u32(a + NAME), 32).split(b"\0")[0] == b"Generic_FollowActor"]
        res["followers"] = len(followers)
        for _ in range(2):
            pl = g.player()
            g("input none")
            g(f"poke {pl + POS:x} " + struct.pack(">3f", SPAWN[0], SPAWN[1] + 0.3, SPAWN[2]).hex())
            time.sleep(1.5 / step)
            s = []; t0 = time.monotonic(); g("input up"); released = False
            while (time.monotonic() - t0) * step < 5:
                t = (time.monotonic() - t0) * step
                if not released and t >= 2: g("input none"); released = True
                s.append([t, pos(pl), [pos(a) for a in followers], eye(g)])
            res["runs"].append(s)
    except Exception as e:
        res["error"] = repr(e)
    finally:
        try: g("quit")
        except Exception: pass
        try: proc.wait(20)
        except Exception: proc.kill()
    text = log.read_text(errors="ignore") if log.exists() else ""
    res["fps"] = [float(x) for x in re.findall(r"\(\d+ frames, ([\d.]+) FPS\)", text)]
    json.dump(res, open(out, "w"))
    print("fps", " ".join(f"{x:.0f}" for x in res["fps"]))
    for s in res["runs"]:
        end = s[-1]
        print("t     player " + " ".join(f"f{i}" for i in range(len(end[2]))) + " eye")
        for t in [1.5, 1.9, 2.0, 2.2, 2.4, 2.6, 2.8, 3.0, 3.3, 3.6, 4.0, 4.5]:
            x = min(s, key=lambda x: abs(x[0] - t))
            print(f"{t:4.1f} {math.dist(x[1], end[1]):5.2f} " +
                  " ".join(f"{math.dist(a, b):5.2f}" for a, b in zip(x[2], end[2])) + f" {math.dist(x[3], end[3]):5.2f}")
    print("done", out, res.get("error", "ok"))


if __name__ == "__main__":
    pos_args = [a for a in sys.argv[1:] if "=" not in a]
    main(pos_args[0], int(pos_args[1]), pos_args[2], dict(a.split("=", 1) for a in sys.argv[1:] if "=" in a))
