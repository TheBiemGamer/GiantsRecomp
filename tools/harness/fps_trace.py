#!/usr/bin/env python3
"""Traces one move frame by frame in lockstep, so several frame rates compare without host-clock jitter.

  fps_trace.py run <exe-dir> <out.json> fig=<dump> [rates=30,60,120,240] [moves=x,b] [reps=1] [motion=true]
  fps_trace.py report <out.json>...

One launch in lockstep at 30 Hz (--harness_lockstep); each rate sets game_step_scale to 30/rate, so every
frame steps the game by exactly 1/rate s (as fps_check.py's step= does, without host-clock jitter). The game is paused and stepped one frame at a time; each frame records the step, the
player position and the movement controller's velocity (player +0xF4, +0x58). A move is a button held for
0.1 s (x) or 1 s (hx); `fall` drops the player from 15 m;
`cam` walks 2 s (cam<s>: that many seconds, such as cam1 or cam0.5), and t_end is then the time the camera eye takes to settle after the release; c<button> taps at 0,
0.2 and 0.7 s; w<button> taps it with the stick held and t_end is the time until the player has walked 0.1 m
(w alone: no button); p<button> holds it 2 s and follows the actors it spawns; `brk` lunges into the next barrel, gourd or pot and follows what it drops; `proj` holds A for 2 s and follows the new actors (projectiles: count, speed, life); `npc`
records the actors within 40 m for 4 s (mean speed of those that move); `clk` the cutscene clock against the summed
steps. hz=<rate> runs the lockstep clock at that rate instead of 30 (game_step_scale is then hz/rate; with one
rate equal to hz the game runs at that real frame rate, for builds whose logic rate differs from it). at=x,y,z starts each move there (Level 213's spawn by default; at=here: where the player stands once it has
control, for other levels); <move>@x:y:z starts that move at x,y,z instead. extra= passes game options, such as --game_data_root of a levels.py rom copy. settle=true: when the player still moves once it stands (a toggle such as a burrow), tap the previous move's button and place it again, so each move starts from rest.
With --logic_30hz_interp=true in extra, each move starts on a frame that runs logic (as every frame does at 30 FPS),
and --logic_interp_blend=false is added, so the camera eye is the logic camera. Each such run lists the frames that ran
logic (logic). Times are game time, 1/rate per frame: the step address keeps 1/30 between logic steps.
Run it from the repository root under gamelock.sh.
"""
import json, math, struct, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fps_check  # noqa: E402
from fps_probe import NAME, POS, SPAWN, TIMER  # noqa: E402

STEP, CTL, VEL = 0x826F8B94, 0xF4, 0x58


def traces(exe_dir, out, opts, rates):
    work = fps_check.ROOT / "out/probe"; work.mkdir(parents=True, exist_ok=True)
    hz = int(opts.get("hz", "30"))
    extra = f"--harness_lockstep=true --harness_fps={hz} {opts.get('extra', '')}"
    if "logic_30hz_interp=true" in extra:  # the camera eye is then the logic camera, not one drawn up to a step behind
        extra += " --logic_interp_blend=false"
    proc, g, log = fps_check.launch(exe_dir, hz, {**opts, "extra": extra}, work, out)
    runs, breakables = [], []
    rate = hz
    try:
        while True:
            try:
                if g.items(g.sets()[0]): break
            except Exception:
                pass
            time.sleep(0.5)
        pos = lambda: struct.unpack(">3f", g.read(g.player() + POS, 12))

        # logic_30hz_interp: logic runs on some frames only, in a pattern of period frames (11 at 165 FPS).
        period = hz // math.gcd(hz, 30) if "logic_30hz_interp=true" in extra else 1

        def adv(n):  # small steps: under load the game can run at a few FPS and a long step times out
            if period > 1:  # as many logic steps as n frames give at 30 FPS: frames without logic change nothing
                k = g("status")["logic_ticks"]; end = k + round(n * 30 / hz)
                while k < end: k = g(f"step {min(4, max(1, int((end - k - 1) * hz / 30)))}")["logic_ticks"]
                return
            for _ in range(n // 4): g("step 4")
            if n % 4: g(f"step {n % 4}")

        phase = set()  # frame numbers mod period that run logic

        def align():
            """With logic_30hz_interp, steps frames without logic until the next frame runs logic, so the move starts
            on a logic step as every frame is one at 30 FPS."""
            st = g("status")
            while period > 1 and (st["frame"] + 1) % period not in phase:
                k = st["logic_ticks"]; st = g("step 1")
                if st["logic_ticks"] != k: raise RuntimeError(f"logic ran on frame {st['frame']}, off its pattern {phase}")
        t0 = time.monotonic()
        while True:
            p0 = pos(); g("input up"); adv(rate); g("resume"); p1 = pos(); g("input none")
            if math.dist(p0, p1) > 0.2: break
            if time.monotonic() - t0 > 300: raise RuntimeError("no control")
            time.sleep(1.0)
        for b in ("x", "y", "x"):  # the first presses close the level's opening dialog
            g(f"input {b}"); adv(max(1, rate // 10)); g("input none"); adv(2 * rate)
        k = g("status")["logic_ticks"]
        for _ in range(2 * period if period > 1 else 0):  # learn the pattern once, before the first move
            st = g("step 1")
            if st["logic_ticks"] != k: phase.add(st["frame"] % period)
            k = st["logic_ticks"]
        if period > 1 and not phase: raise RuntimeError("logic_30hz_interp is set, but no frame ran logic")
        g(f"shot {Path(out).resolve().with_suffix('')}_start.ppm 480")
        at = opts.get("at", f"{SPAWN[0]},{SPAWN[1] + 0.01},{SPAWN[2]}")
        start = pos() if at == "here" else tuple(map(float, at.split(",")))
        last = None
        for rate, token in [(r, mv) for r in rates for mv in opts.get("moves", "x,b").split(",")]:
            mv, _, own = token.partition("@")
            g(f"set game_step_scale {hz / rate}"); g(f"set frame_rate_motion_fix {opts.get('motion', 'true')}")
            for rep in range(int(opts.get("reps", "1"))):
                pl = g.player(); g("input none")

                def place():
                    g(f"poke {pl + POS:x} " + struct.pack(">3f", *(tuple(map(float, own.split(":"))) if own else start)).hex())
                    adv(rate)
                    for _ in range(40):  # wait until the player stands
                        a = pos(); adv(max(1, rate // 5))
                        if abs(pos()[1] - a[1]) < 0.002: break
                place()
                # A toggle move (Terrafin's burrow, Bug Man's drift) runs until its button comes again: leave it first.
                for _ in range(3 if opts.get("settle") == "true" and last else 0):
                    a = pos(); adv(max(1, rate // 5))
                    if math.dist(a[::2], pos()[::2]) < 0.01: break
                    g(f"input {last}"); adv(max(1, rate // 10)); g("input none"); adv(rate); place()
                last = mv[-1] if mv[-1] in "xyab" and not mv.startswith("cam") else None
                ctl = g.u32(pl + CTL)
                align()
                if mv == "fall":
                    p = pos(); g(f"poke {pl + POS:x} " + struct.pack(">3f", p[0], p[1] + 15, p[2]).hex()); hold = 0
                elif mv.startswith("cam"):
                    hold = round(cam_walk(mv) * rate); g("input up")
                elif mv in ("npc", "clk", "hud"):
                    hold = 0
                    near = [a for a in g.items(g.sets()[1]) if math.dist(pos(), struct.unpack(">3f", g.read(a + POS, 12))) < 40]
                    names = [name(g, a) for a in near]
                    ch = g.find("CutsceneHandler")
                elif mv == "brk":  # face a breakable, lunge into it, follow the coins it drops
                    if not breakables:
                        breakables.extend(a for a in g.items(g.sets()[1]) if name(g, a).lower().startswith(("barrel", "gourd", "pottery")))
                    tgt = breakables.pop(0); tp = struct.unpack(">3f", g.read(tgt + POS, 12))
                    a = pos(); g("input up"); adv(max(1, rate // 3)); g("input none"); adv(rate // 2); b = pos()
                    dx, dz = b[0] - a[0], b[2] - a[2]; k = math.hypot(dx, dz) or 1.0
                    g(f"poke {pl + POS:x} " + struct.pack(">3f", tp[0] - 1.8 * dx / k, tp[1] + 0.3, tp[2] - 1.8 * dz / k).hex())
                    adv(rate); align(); hold = round(0.1 * rate); seen = set(g.items(g.sets()[1])); g("input x")
                elif mv == "proj" or held(mv):  # hold the button (A for proj): the actors it spawns
                    hold = 2 * rate; seen = set(g.items(g.sets()[1])); g(f"input {'a' if mv == 'proj' else mv[1:]}")
                elif walked(mv):  # tap the button with the stick held: how long the move keeps the player from walking
                    hold = round(0.1 * rate); g(f"input {mv[1:] + '+' if len(mv) > 1 else ''}up")
                elif combo(mv):
                    hold = round(0.1 * rate); g(f"input {mv[1:]}")
                else:
                    hold = round((1.0 if mv.startswith("h") else 0.1) * rate); g(f"input {mv.lstrip('h')}")
                s = []; p_start = pos()  # the first sample is taken after the first step, which can move already
                lt = [g("status")["logic_ticks"]]  # logic_30hz_interp: the frames that ran logic
                taps = [round(k * rate) for k in (0.2, 0.7)] if combo(mv) else []  # whole frames at 30, 60, 120, 165, 240
                for f in range(int((5.0 if mv.startswith("cam") or mv == "brk" else 4.0 if mv in ("npc", "clk") else 8.0 if mv == "hud" else 2.5) * rate)):
                    if f == hold and hold: g("input up" if walked(mv) else "input none")
                    if f in taps: g(f"input {mv[1:]}")
                    if any(f == t + hold for t in taps): g("input none")
                    lt.append(g("step 1")["logic_ticks"])
                    st = struct.unpack(">f", g.read(STEP, 4))[0]
                    if mv == "npc":
                        s.append([f, st, *[c for a in near for c in struct.unpack(">3f", g.read(a + POS, 12))]])
                        continue
                    if mv in ("proj", "brk") or held(mv):
                        new = [a for a in g.items(g.sets()[1]) if a not in seen]
                        s.append([f, st, *pos(), {f"{a:x}": struct.unpack(">3f", g.read(a + POS, 12)) for a in new}])
                        continue
                    if mv == "hud":  # a shot about every 1/30 s of game time, to read the HUD (challenge timer) against it
                        if f % max(1, round(rate / 30)) == 0:
                            g(f"shot {Path(out).resolve().parent}/{Path(out).stem}_hud_{rate}_{f * 1000 // rate:05d}.ppm 480")
                        s.append([f, st])
                        continue
                    if mv == "clk":
                        s.append([f, st, struct.unpack(">f", g.read(ch + TIMER, 4))[0]])
                        continue
                    s.append([f, st, *pos(), *struct.unpack(">3f", g.read(ctl + VEL, 12)),
                              *(fps_check.eye(g) if mv.startswith("cam") else ())])
                spawned = {k for x in s if len(x) > 5 and isinstance(x[-1], dict) for k in x[-1]}
                logic = [f for f in range(len(lt) - 1) if lt[f + 1] != lt[f]]
                runs.append({"rate": rate, "move": token, "rep": rep, "s": s, "p0": p_start, **({"logic": logic} if logic else {}), **({"names": names} if mv == "npc" else {}),
                             **({"spawned": {k: name(g, int(k, 16)) for k in spawned}} if spawned else {}),
                             **({"target": name(g, tgt), "broke": tgt not in g.items(g.sets()[1])} if mv == "brk" else {})})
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


def cam_walk(mv):
    return float(mv[3:] or 2)


def held(mv):  # p<button>
    return len(mv) == 2 and mv[0] == "p"


def walked(mv):  # w<button>, or w alone (no button) as the reference
    return mv[0] == "w" and len(mv) <= 2


def combo(mv):  # c<button>: taps at 0, 0.2 and 0.7 s
    return len(mv) == 2 and mv[0] == "c"


def name(g, a):
    try:  # a removed actor's memory may be reused
        p = g.u32(a + NAME)
        return g.read(p, 64).split(b"\0")[0].decode("latin1") if p else "?"
    except RuntimeError:
        return "?"


def run(exe_dir, out, opts):
    fps_check.FIGURE = Path(opts["fig"]).resolve()
    exe_dir = Path(exe_dir).resolve()
    res = {"opts": opts, "runs": traces(exe_dir, out, opts, [int(r) for r in opts.get("rates", "30,60,120,240").split(",")])}
    json.dump(res, open(out, "w"))
    print("done", out)


def summary(r):
    r = {**r, "move": r["move"].partition("@")[0]}
    n = 30 * sum(x[1] for x in r["s"]) / len(r["s"])
    # Game time of a frame is 1/rate in every mode. The step read at STEP is not: with logic_30hz_interp the game
    # skips its update between logic steps, so the address keeps 1/30 on every frame.
    s = [[x[0], 1 / r["rate"], *x[2:]] for x in r["s"]]
    if r["move"] == "hud":
        return {"d": 0.0, "top": 0.0, "t_end": sum(x[1] for x in s), "n": n}
    if r["move"] == "clk":  # script clock advance per second of summed frame steps
        return {"d": (s[-1][2] - s[0][2]) / sum(x[1] for x in s[1:]), "top": 0.0, "t_end": 0.0, "n": n}
    if walked(r["move"]):  # t_end: game time until the player is 0.1 m from the start
        T = 0.0
        for x in s:
            T += x[1]
            if math.dist((x[2], x[4]), (s[0][2], s[0][4])) > 0.1: break
        p0 = r.get("p0", s[0][2:5])
        return {"d": math.dist((p0[0], p0[2]), (s[-1][2], s[-1][4])), "top": 0.0, "t_end": T, "n": n}
    if r["move"] in ("proj", "brk") or held(r["move"]):  # new actors (projectiles, coins): count, mean speed over their first 0.2 s, mean life
        life, first, speed = {}, {}, []
        for x in s:
            for a, p in x[5].items():
                life[a] = life.get(a, 0.0) + x[1]; first.setdefault(a, []).append((x[1], p))
        for a, tr in first.items():
            t = d = 0.0
            for (dt, p), (_, q) in zip(tr, tr[1:]):
                if t >= 0.2: break
                t += dt; d += math.dist(p, q)
            if t > 0: speed.append(d / t)
        k = len(life)
        return {"d": sum(speed) / len(speed) if speed else 0.0, "top": float(k), "t_end": sum(life.values()) / k if k else 0.0, "n": n}
    if r["move"] == "npc":  # mean speed of the actors that move, m/s of game time
        T = sum(x[1] for x in s[1:]); sp = []
        for i in range(len(r["names"])):
            d = sum(math.dist(a[2 + 3 * i:5 + 3 * i], b[2 + 3 * i:5 + 3 * i]) for a, b in zip(s, s[1:]))
            if d > 0.1: sp.append(d / T)
        return {"d": sum(sp) / len(sp) if sp else 0.0, "top": float(len(sp)), "t_end": 0.0, "n": n}
    p0 = r.get("p0", s[0][2:5]); end = s[-1][2:5]
    if r["move"].startswith("cam"):  # eye settle after the stick is released, as fps_check.py measures it
        rel = round(cam_walk(r["move"]) * r["rate"])
        after = [x for x in s if x[0] >= rel]; e = after[-1][8:11]
        t = (next(x[0] for x in after if math.dist(x[8:11], e) < 0.05) - rel) / r["rate"]
        return {"d": math.dist((p0[0], p0[2]), (end[0], end[2])), "top": 0.0, "t_end": t, "n": n}
    moving = [x for x in s if math.dist(x[2:5], end) > 0.01]
    top = max(x[3] for x in s) - p0[1]
    return {"d": math.dist((p0[0], p0[2]), (end[0], end[2])), "top": top,
            "t_end": (moving[-1][0] + 1) / r["rate"] if moving else 0.0, "n": n}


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
