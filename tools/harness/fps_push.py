#!/usr/bin/env python3
"""Measures how far each attack moves the player, for one figure, at several frame rates with the motion
fix on and off, in one launch.

  fps_push.py run <exe-dir> <out.json> fig=<dump> [moves=hup,b,a,x,ha,hx] [modes=30:1,60:1,120:1,60:0.25] [reps=3]
  fps_push.py report <out.json>...

A move is a button tapped for 0.1 s (x) or held for 1 s (hx, hup walks); top is the highest point reached (b jumps; a and x are the first two attacks). A mode is frame_rate_limit:game_step_scale;
a step scale below 1 emulates rate/step FPS in slow motion. Each mode runs with frame_rate_motion_fix off,
then on. Distances are horizontal, from the start position to where the player stands 2.5 game seconds later.
at=x,y,z starts each move there instead of the hub spawn; give the ground height, since a player put
higher up can hover and then travel further. Run it from the repository root under gamelock.sh. Make a figure with blank_figure.py.
"""
import json, math, struct, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fps_check  # noqa: E402
from fps_probe import POS, SPAWN  # noqa: E402

STEP = 0x826F8B94


def run(exe_dir, out, opts):
    exe_dir = Path(exe_dir).resolve()
    fps_check.FIGURE = Path(opts["fig"]).resolve()
    work = fps_check.ROOT / "out/probe"; work.mkdir(parents=True, exist_ok=True)
    moves = opts.get("moves", "hup,b,a,x,ha,hx").split(",")
    modes = [tuple(m.split(":")) for m in opts.get("modes", "30:1,60:1,120:1,60:0.25").split(",")]
    reps = int(opts.get("reps", "3"))
    start = tuple(map(float, opts["at"].split(","))) if "at" in opts else (SPAWN[0], SPAWN[1] + 0.01, SPAWN[2])
    res = {"opts": opts, "runs": []}
    # A frame_rate_limit raised while the game runs stays at 60 FPS, so launch at the highest rate.
    proc, g, log = fps_check.launch(exe_dir, max(int(r) for r, _ in modes), {**opts, "motion": "false"}, work, out)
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
            if math.dist(p0, p1) > 0.2: break
            if time.monotonic() - t0 > 180: raise RuntimeError("no control")
            time.sleep(1.5)
        for b in ("x", "y", "x"):  # the first presses close the level's opening dialog
            g(f"input {b}"); time.sleep(0.1); g("input none"); time.sleep(2)
        for rate, step in modes:
            g(f"set frame_rate_limit {rate}"); g(f"set game_step_scale {step}")
            st = float(step)
            sleep = lambda t: time.sleep(t / st)
            for motion in ("false", "true"):
                g(f"set frame_rate_motion_fix {motion}")
                for mv in moves:
                    hold = 1.0 if mv.startswith("h") else 0.1
                    btn = mv.lstrip("h")
                    for _ in range(reps):
                        g("input none")
                        g(f"poke {g.player() + POS:x} " + struct.pack(">3f", *start).hex())
                        sleep(1.0)
                        for _ in range(40):  # a move started before landing travels further (air physics)
                            a = pos(); sleep(0.2)
                            if abs(pos()[1] - a[1]) < 0.002: break
                        p0 = pos(); steps = []; top = p0[1]; t0 = time.monotonic(); g(f"input {btn}")
                        released = False
                        while (time.monotonic() - t0) * st < 2.5:
                            if not released and (time.monotonic() - t0) * st >= hold: g("input none"); released = True
                            steps.append(struct.unpack(">f", g.read(STEP, 4))[0]); top = max(top, pos()[1]); time.sleep(0.02)
                        p1 = pos()
                        res["runs"].append({"rate": int(rate), "step": st, "motion": motion == "true", "move": mv,
                                            "d": math.dist((p0[0], p0[2]), (p1[0], p1[2])), "dy": p1[1] - p0[1], "y0": p0[1], "top": top - p0[1],
                                            "dir": math.degrees(math.atan2(p1[2] - p0[2], p1[0] - p0[0])),
                                            "n": 30 * sum(steps) / len(steps)})
                        sleep(1.0)
    except Exception as e:
        res["error"] = repr(e)
    finally:
        try: g("quit")
        except Exception: pass
        try: proc.wait(20)
        except Exception: proc.kill()
    json.dump(res, open(out, "w")); print("done", out, res.get("error", "ok"))


def report(paths):
    for p in paths:
        r = json.load(open(p)); print(Path(p).name, r.get("error") or "")
        groups = {}
        for x in r["runs"]:
            groups.setdefault((x["move"], x["rate"], x["step"], x["motion"]), []).append(x)
        ref = {}
        for (mv, rate, st, mo), xs in groups.items():
            d = sum(x["d"] for x in xs) / len(xs)
            if rate == 30 and st == 1 and not mo: ref[mv] = d
        for (mv, rate, st, mo), xs in groups.items():
            d = sum(x["d"] for x in xs) / len(xs); n = sum(x["n"] for x in xs) / len(xs)
            top = sum(x.get("top", 0) for x in xs) / len(xs)
            fps = 30 / n if n else 0
            dev = f"{100 * (d / ref[mv] - 1):+.1f}%" if ref.get(mv) else ""
            print(f"  {mv:3} {rate:3}/{st:<5} {'on ' if mo else 'off'} eff_fps~{fps:5.1f} d={d:5.2f} m {dev:>7} top={top:4.2f}  "
                  + " ".join(f"{x['d']:.2f}" for x in xs))


if __name__ == "__main__":
    if sys.argv[1] == "run":
        pos_args = [a for a in sys.argv[2:] if "=" not in a]
        run(pos_args[0], pos_args[1], dict(a.split("=", 1) for a in sys.argv[2:] if "=" in a))
    else:
        report(sys.argv[2:])
