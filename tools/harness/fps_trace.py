#!/usr/bin/env python3
"""Traces one move frame by frame in lockstep, so several frame rates compare without host-clock jitter.

  fps_trace.py run <exe-dir> <out.json> fig=<dump> [rates=30,60,120,240] [moves=x,b] [reps=1] [motion=true]
  fps_trace.py report <out.json>...

One launch in lockstep at 30 Hz (--harness_lockstep); each rate sets game_step_scale to 30/rate, so every
frame steps the game by exactly 1/rate s (as fps_check.py's step= does, without host-clock jitter). The game is paused and stepped one frame at a time; each frame records the step, the
player position and the movement controller's velocity (player +0xF4, +0x58). A move is a button held for
0.1 s (x) or 1 s (hx); `fall` drops the player from 15 m;
`cam` walks 2 s, and t_end is then the time the camera eye takes to settle after the release. at=x,y,z starts each move there.
Run it from the repository root under gamelock.sh.
"""
import json, math, struct, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fps_check  # noqa: E402
from fps_probe import POS, SPAWN  # noqa: E402

STEP, CTL, VEL = 0x826F8B94, 0xF4, 0x58


def traces(exe_dir, out, opts, rates):
    work = fps_check.ROOT / "out/probe"; work.mkdir(parents=True, exist_ok=True)
    extra = f"--harness_lockstep=true --harness_fps=30 {opts.get('extra', '')}"
    proc, g, log = fps_check.launch(exe_dir, 30, {**opts, "extra": extra}, work, out)
    runs = []
    rate = 30
    try:
        while True:
            try:
                if g.items(g.sets()[0]): break
            except Exception:
                pass
            time.sleep(0.5)
        pos = lambda: struct.unpack(">3f", g.read(g.player() + POS, 12))

        def adv(n):  # small steps: under load the game can run at a few FPS and a long step times out
            for _ in range(n // 4): g("step 4")
            if n % 4: g(f"step {n % 4}")
        t0 = time.monotonic()
        while True:
            p0 = pos(); g("input up"); adv(rate); g("resume"); p1 = pos(); g("input none")
            if math.dist(p0, p1) > 0.2: break
            if time.monotonic() - t0 > 300: raise RuntimeError("no control")
            time.sleep(1.0)
        for b in ("x", "y", "x"):  # the first presses close the level's opening dialog
            g(f"input {b}"); adv(max(1, rate // 10)); g("input none"); adv(2 * rate)
        start = tuple(map(float, opts["at"].split(","))) if "at" in opts else (SPAWN[0], SPAWN[1] + 0.01, SPAWN[2])
        for rate, mv in [(r, mv) for r in rates for mv in opts.get("moves", "x,b").split(",")]:
            g(f"set game_step_scale {30 / rate}"); g(f"set frame_rate_motion_fix {opts.get('motion', 'true')}")
            for rep in range(int(opts.get("reps", "1"))):
                pl = g.player(); g("input none")
                g(f"poke {pl + POS:x} " + struct.pack(">3f", *start).hex())
                adv(rate)
                for _ in range(40):  # wait until the player stands
                    a = pos(); adv(max(1, rate // 5))
                    if abs(pos()[1] - a[1]) < 0.002: break
                ctl = g.u32(pl + CTL)
                if mv == "fall":
                    p = pos(); g(f"poke {pl + POS:x} " + struct.pack(">3f", p[0], p[1] + 15, p[2]).hex()); hold = 0
                elif mv == "cam":
                    hold = 2 * rate; g("input up")
                else:
                    hold = round((1.0 if mv.startswith("h") else 0.1) * rate); g(f"input {mv.lstrip('h')}")
                s = []
                for f in range(int((5.0 if mv == "cam" else 2.5) * rate)):
                    if f == hold and hold: g("input none")
                    g("step 1")
                    st = struct.unpack(">f", g.read(STEP, 4))[0]
                    s.append([f, st, *pos(), *struct.unpack(">3f", g.read(ctl + VEL, 12)),
                              *(fps_check.eye(g) if mv == "cam" else ())])
                runs.append({"rate": rate, "move": mv, "rep": rep, "s": s})
                g("input none"); adv(rate)
                json.dump({"opts": opts, "runs": runs}, open(out, "w"))
    except Exception as e:
        runs.append({"rate": rate, "error": repr(e)})
    finally:
        try: g("quit")
        except Exception: pass
        try: proc.wait(20)
        except Exception: proc.kill()
    return runs


def run(exe_dir, out, opts):
    fps_check.FIGURE = Path(opts["fig"]).resolve()
    exe_dir = Path(exe_dir).resolve()
    res = {"opts": opts, "runs": traces(exe_dir, out, opts, [int(r) for r in opts.get("rates", "30,60,120,240").split(",")])}
    json.dump(res, open(out, "w"))
    print("done", out)


def summary(r):
    s = r["s"]; p0 = s[0][2:5]; end = s[-1][2:5]
    if r["move"] == "cam":  # eye settle after the stick is released at 2 s, as fps_check.py measures it
        after = [x for x in s if x[0] >= 2 * r["rate"]]; e = after[-1][8:11]
        t = next(x[0] for x in after if math.dist(x[8:11], e) < 0.05) / r["rate"] - 2
        return {"d": math.dist((p0[0], p0[2]), (end[0], end[2])), "top": 0.0, "t_end": t, "n": 30 * sum(x[1] for x in s) / len(s)}
    moving = [x for x in s if math.dist(x[2:5], end) > 0.01]
    top = max(x[3] for x in s) - p0[1]
    return {"d": math.dist((p0[0], p0[2]), (end[0], end[2])), "top": top,
            "t_end": (moving[-1][0] + 1) / r["rate"] if moving else 0.0, "n": 30 * sum(x[1] for x in s) / len(s)}


def report(paths):
    for p in paths:
        res = json.load(open(p)); print(Path(p).name)
        ref = {}
        for r in res["runs"]:
            if "error" in r: print("  error", r["rate"], r["error"]); continue
            m = summary(r)
            if r["rate"] == 30: ref.setdefault(r["move"], m)
            b = ref.get(r["move"])
            dev = lambda k: f"{100 * (m[k] / b[k] - 1):+6.1f}%" if b and b[k] else "      "
            print(f"  {r['move']:4} {r['rate']:3} n={m['n']:.3f} d={m['d']:6.3f} {dev('d')} top={m['top']:6.3f} {dev('top')}"
                  f" t_end={m['t_end']:.3f} {dev('t_end')}")


if __name__ == "__main__":
    if sys.argv[1] == "run":
        pos_args = [a for a in sys.argv[2:] if "=" not in a]
        run(pos_args[0], pos_args[1], dict(a.split("=", 1) for a in sys.argv[2:] if "=" in a))
    else:
        report(sys.argv[2:])
