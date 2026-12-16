#!/usr/bin/env python3
"""Lists, frame by frame in lockstep, which script ops write the player's movement velocity during a move.

  fps_ops.py <exe-dir> <out.json> fig=<dump> [rates=30,165] [move=wa] [frames_s=0.8] [at=x,y,z|here] [watch=vel|pos]

Same setup and moves as fps_trace.py (x, hx, a, wa, ...), plus w (walk) and hw (walk 1 s, then let go): each write to the movement controller's velocity
(player +0xF4, +0x58) records the running script and its op index (PC - 1; the index grtool prints), and the
recompiled function that wrote. `report` names the scripts and prints one line per frame.
  fps_ops.py report <out.json>
Run it from the repository root under gamelock.sh.
"""
import json, math, struct, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fps_check  # noqa: E402
from fps_probe import POS, SPAWN  # noqa: E402
from fps_trace import STEP, CTL, VEL  # noqa: E402


def run(exe_dir, out, opts):
    fps_check.FIGURE = Path(opts["fig"]).resolve()
    exe_dir = Path(exe_dir).resolve(); work = fps_check.ROOT / "out/probe"; work.mkdir(parents=True, exist_ok=True)
    extra = f"--harness_lockstep=true --harness_fps=30 {opts.get('extra', '')}"
    proc, g, log = fps_check.launch(exe_dir, 30, {**opts, "extra": extra}, work, out)
    res = {"opts": opts, "runs": [], "scripts": {}}
    try:
        while True:
            try:
                if g.items(g.sets()[0]): break
            except Exception:
                pass
            time.sleep(0.5)
        pos = lambda: struct.unpack(">3f", g.read(g.player() + POS, 12))

        def adv(n):
            for _ in range(n // 4): g("step 4")
            if n % 4: g(f"step {n % 4}")
        t0 = time.monotonic()
        while True:
            p0 = pos(); g("input up"); adv(30); g("resume"); p1 = pos(); g("input none")
            if math.dist(p0, p1) > 0.2: break
            if time.monotonic() - t0 > 300: raise RuntimeError("no control")
            time.sleep(1.0)
        for b in ("x", "y", "x"):
            g(f"input {b}"); adv(3); g("input none"); adv(60)
        at = opts.get("at", f"{SPAWN[0]},{SPAWN[1] + 0.01},{SPAWN[2]}")
        start = pos() if at == "here" else tuple(map(float, at.split(",")))
        mv = opts.get("move", "wa")
        for rate in [int(r) for r in opts.get("rates", "30,165").split(",")]:
            g(f"set game_step_scale {30 / rate}")
            pl = g.player(); g("input none")
            g(f"poke {pl + POS:x} " + struct.pack(">3f", *start).hex())
            adv(rate)
            for _ in range(40):
                a = pos(); adv(max(1, rate // 5))
                if abs(pos()[1] - a[1]) < 0.002: break
            ctl = g.u32(pl + CTL)
            g(f"watch {(pl + POS if opts.get('watch') == 'pos' else ctl + VEL):x} 12"); g("hits")
            walked = mv.lstrip("h")[0] == "w"
            button = mv.lstrip("h")[1:] if walked else mv.lstrip("h")
            hold = round((1.0 if mv.startswith("h") else 0.1) * rate)
            g(f"input {(button + '+up' if button else 'up') if walked else button}")
            s = []
            for f in range(int(float(opts.get("frames_s", "0.8")) * rate)):
                if f == hold: g("input up" if walked and not mv.startswith("h") else "input none")
                g("step 1")
                h = g("hits")
                s.append({"f": f, "step": struct.unpack(">f", g.read(STEP, 4))[0], "pos": pos(),
                          "vel": struct.unpack(">3f", g.read(ctl + VEL, 12)),
                          "w": [(x["script"], x["pc"] - 1, x["rip"], x["addr"]) for x in h["hits"]]})
            g("unwatch"); g("input none"); adv(rate)
            res["runs"].append({"rate": rate, "move": mv, "s": s})
            json.dump(res, open(out, "w"))
        for sc in {w[0] for r in res["runs"] for x in r["s"] for w in x["w"]}:
            try:
                p = g.u32(int(sc, 16) + 8) & ~1
                res["scripts"][sc] = g.read(p, 128).split(b"\0")[0].decode("latin1").split("/")[-1]
            except Exception:
                res["scripts"][sc] = "?"
    except Exception as e:
        res["error"] = repr(e)
    finally:
        try: g("quit")
        except Exception: pass
        try: proc.wait(20)
        except Exception: proc.kill()
    json.dump(res, open(out, "w")); print("done", out, res.get("error", "ok"))


def report(path):
    res = json.load(open(path)); sc = res["scripts"]
    for r in res["runs"]:
        print("rate", r["rate"], r["move"]); t = 0.0
        for x in r["s"]:
            t += x["step"]; v = x["vel"]
            ws = " ".join(f"{sc.get(a, a)[:14]}:{pc}@{rip}" for a, pc, rip, _ in dict.fromkeys(map(tuple, x["w"])))
            print(f"  {t:6.3f} h={math.hypot(v[0], v[2]):6.2f} vy={v[1]:6.2f} {ws}")


if __name__ == "__main__":
    if sys.argv[1] == "report":
        report(sys.argv[2])
    else:
        a = [x for x in sys.argv[1:] if "=" not in x]
        run(a[0], a[1], dict(x.split("=", 1) for x in sys.argv[1:] if "=" in x))
