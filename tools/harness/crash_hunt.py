#!/usr/bin/env python3
"""Long run of seeded random controller input over menus, the figure library and levels, to find
access-violation floods, hangs and crashes.

    crash_hunt.py --minutes 30 [--seed N] [--levels 'Level_*,PvP_*'] [--out dir] [-- game options]
    crash_hunt.py --replay <out>/summary.json:<session> [--steps N]

Each session boots the title screen or a level (levels.py's list; a copy-on-write rom/ per level), with
its own --user_data_root holding copies of the figure files, the software portal and a second pad.
Player 1 picks a figure at the portal prompt (and in a battle level player 2 opens its library), then
the session plays random but valid input: stick moves, A/B/X/Y, Start, Back, the D-pad in menus, Start and A on
the second pad (player 2 joins and works the library; 30 % of inputs in battle levels, 5 % elsewhere). Each session draws from its own seed (run seed and
session number), and every step draws the same random numbers whatever the game shows, so a replay
presses the same inputs in the same order; the game's own timing still varies, so a replay can miss a
rare failure. health.Health watches every step; a failure saves the last 200 log lines, a shot and the
last 30 inputs, kills the game by PID and starts the next session.

Writes <out>/summary.json, <out>/summary.md and <out>/<session>/steps.jsonl. Takes one functional game
slot per session (sessions last 3 to 6 minutes, inside the 10-minute slot rule).
"""
import argparse
import collections
import fnmatch
import json
import os
import random
import signal
import sys
import time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common  # noqa: E402
import health  # noqa: E402
import levels  # noqa: E402
import smoke  # noqa: E402

DEFAULT_LEVELS = "Title,Level_*,PvP_*,Challenge_Level_0*,Arena_Challenge_*_000"
MENU_KEYS = ["up", "down", "left", "right", "a", "a", "b", "start"]
PLAY_BUTTONS = ["a", "x", "y", "b", "start", "back"]


def pick_target(rng, names):
    name = rng.choice(names)
    return name, ("front end" if name == "Title" else levels.kind(name))


def action(rng, in_menu, p2=0.05):
    """One input line for the harness socket. Draws four numbers always, so the sequence of draws does
    not depend on what the game shows. p2 is the share of inputs on the second pad."""
    r, x, y, n = rng.random(), rng.uniform(-1, 1), rng.uniform(-1, 1), rng.randint(4, 90)
    if r < p2:  # player 2 joins with Start and works the library with the D-pad and A/B
        return f"input2 {MENU_KEYS[int((y + 1) / 2 * len(MENU_KEYS)) % len(MENU_KEYS)]} 6"
    if in_menu:
        return f"input {MENU_KEYS[int((x + 1) / 2 * len(MENU_KEYS)) % len(MENU_KEYS)]} 6"
    if r < 0.55 + p2:
        return f"input lx={x:.2f}+ly={y:.2f} {n}"
    if r < 0.65 + p2:
        return f"input rx={x:.2f} {n}"
    return f"input {PLAY_BUTTONS[int((y + 1) / 2 * len(PLAY_BUTTONS)) % len(PLAY_BUTTONS)]} 6"


def warm_up(s, rng, battle, rec):
    """Random presses rarely reach the figure library's two filled elements, so a session starts like a
    player: player 1 picks a figure at the portal prompt and, in a battle level, player 2 opens its library."""
    element, figure = rng.choice([("Fire", "Eruptor"), ("Magic", "Spyro")])
    end = time.time() + 90
    while s.m.state()["page"] != smoke.GRID_PAGE and time.time() < end:
        s.h.sleep(2)
    if s.m.state()["page"] != smoke.GRID_PAGE:
        rec["warm_up"] = "no library at the prompt"
        return
    try:
        s.carousel_pick(element, figure)
        s.to_play()
        rec["warm_up"] = f"player 1 picked {figure}"
        if battle:
            s.h.sleep(5)
            s.ctl.cmd("input2 start 6")
            s.h.wait(120)
            for _ in range(8):
                if s.m.state()["focus_text"] == "Choose a Skylander":
                    break
                s.ctl.cmd("input2 right 6")
                s.h.wait(25)
            s.ctl.cmd("input2 a 6")
            s.h.wait(120)
            rec["warm_up"] += f"; player 2 at {s.m.state()['page']!r}"
    except AssertionError as e:  # the hunt goes on from wherever the game is
        rec["warm_up"] = f"stopped: {e}"


def session(a, n, seed, name, steps=None):
    """Runs one game with random input until its time or step count ends. Returns its record."""
    rng = random.Random(seed)
    length = rng.uniform(180, 360)
    rec = {"session": n, "seed": seed, "level": name, "steps": 0, "result": "ok", "seconds": 0, "pages": []}
    t0, last = time.time(), collections.deque(maxlen=30)
    s = None
    try:
        farm = Path(common.ROOT) / "out/compat"
        farm.mkdir(parents=True, exist_ok=True)
        rom = common.front_end_rom() if name == "Title" else str(levels.rom_farm(name, farm))
        s = smoke.Session(a, f"s{n:03d}", rom, extra=["--harness_pad2"])
        log = open(os.path.join(s.dir, "steps.jsonl"), "w")
        s.h.sleep(20)  # boot; the random input starts in the load
        if name != "Title":
            warm_up(s, rng, levels.kind(name) == "battle", rec)
        while (steps is None and time.time() - t0 < length and time.time() < a.deadline) or (steps and rec["steps"] < steps):
            st = s.m.state()
            line = action(rng, st["page"] not in smoke.IN_PLAY, 0.3 if levels.kind(name) == "battle" else 0.05)
            frame = s.h.poll()["frame"]
            s.ctl.cmd(line)
            entry = {"i": rec["steps"], "t": round(time.time() - t0, 1), "frame": frame, "page": st["page"], "input": line}
            last.append(entry)
            if st["page"] not in rec["pages"]:
                rec["pages"].append(st["page"])
            log.write(json.dumps(entry) + "\n")
            rec["steps"] += 1
            s.h.sleep(rng.uniform(0.3, 2.5))
        s.h.poll()
        s.shot("end")
    except Exception as e:  # noqa: BLE001 - any failure ends the session and is recorded
        rec["result"] = f"{type(e).__name__}: {e}"[:300]
        rec["last_inputs"] = list(last)
        if s:
            rec["log"] = s.h.dump(s.dir, "fail")
            rec["shot"] = os.path.join(s.dir, "fail.png")
            rec["avs"] = s.h.avs
    finally:
        if s:
            rec["avs"] = s.h.avs
            s.close()
    rec["seconds"] = round(time.time() - t0)
    return rec


def write_summary(a, recs):
    json.dump({"seed": a.seed, "levels": a.levels, "sessions": recs}, open(a.out / "summary.json", "w"), indent=1)
    fails = [r for r in recs if r["result"] != "ok"]
    lines = [f"# Crash hunt {a.out.name}", "",
             f"Seed {a.seed}; {len(recs)} sessions, {sum(r['steps'] for r in recs)} inputs, "
             f"{sum(r['seconds'] for r in recs) / 60:.0f} minutes of play; {len(fails)} failures.", "",
             "| # | level | start | inputs | s | AVs | result | pages |", "|---|---|---|---|---|---|---|---|"]
    lines += [f"| {r['session']} | {r['level']} | {r.get('warm_up', '')} | {r['steps']} | {r['seconds']} | {r.get('avs', 0)} | "
              f"{r['result'][:120]} | {', '.join(p or '(play)' for p in r['pages'])[:200]} |" for r in recs]
    for r in fails:
        lines += ["", f"## Session {r['session']}: {r['level']}", "", f"- {r['result']}",
                  f"- replay: `crash_hunt.py --replay {a.out / 'summary.json'}:{r['session']}`",
                  f"- log: {r.get('log')}", "- last inputs:"]
        lines += [f"  - {x['t']} s, frame {x['frame']}, page `{x['page']}`: `{x['input']}`" for x in r.get("last_inputs", [])[-10:]]
    (a.out / "summary.md").write_text("\n".join(lines) + "\n")


def main():
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))  # so the session's finally stops the game
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--minutes", type=float, default=30, help="time budget; the last session may run a few minutes over")
    ap.add_argument("--seed", type=int, default=None)
    ap.add_argument("--levels", default=DEFAULT_LEVELS, help="comma list of level names or globs (Title is the front end)")
    ap.add_argument("--replay", help="<summary.json>:<session>: runs that session again with its seed and level")
    ap.add_argument("--steps", type=int, help="with --replay: stop after this many inputs (default: as recorded)")
    ap.add_argument("--out", type=Path)
    ap.add_argument("--bin", default=common.BIN)
    ap.add_argument("--av-limit", type=int, default=50)
    ap.add_argument("--stall", type=float, default=25)
    argv = sys.argv[1:]
    cut = argv.index("--") if "--" in argv else len(argv)
    a = ap.parse_args(argv[:cut])
    a.game_args = argv[cut + 1:]
    a.seed = a.seed if a.seed is not None else int(time.time()) % 100000
    a.out = (a.out or Path(common.ROOT) / "out/crash_hunt" / time.strftime("%Y%m%d-%H%M%S")).resolve()
    a.out.mkdir(parents=True, exist_ok=True)
    a.figures = smoke.make_figures(str(a.out / "figures"))
    a.deadline = time.time() + a.minutes * 60

    if a.replay:
        path, n = a.replay.rsplit(":", 1)
        old = next(r for r in json.load(open(path))["sessions"] if r["session"] == int(n))
        rec = session(a, int(n), old["seed"], old["level"], steps=a.steps or old["steps"] + 1)
        print(json.dumps(rec, indent=1))
        sys.exit(0 if rec["result"] == "ok" else 1)

    names = ["Title"] + sorted(p.stem for p in (Path(common.ROOT) / "rom/level").glob("*.bld"))
    names = [x for x in names if any(fnmatch.fnmatch(x, g) for g in a.levels.split(","))]
    rng, recs, n = random.Random(a.seed), [], 0
    while time.time() < a.deadline:
        n += 1
        name, kind = pick_target(rng, names)
        r = session(a, n, rng.randrange(1 << 30), name)
        recs.append(r)
        print(f"session {n} {name} ({kind}): {r['steps']} inputs, {r['seconds']} s, AV {r.get('avs', 0)}, {r['result']}", flush=True)
        write_summary(a, recs)
    write_summary(a, recs)
    fails = sum(r["result"] != "ok" for r in recs)
    print(f"{len(recs)} sessions, {fails} failures; {a.out / 'summary.md'}")
    sys.exit(1 if fails else 0)


def selftest():
    # A replay draws the same inputs whatever the game shows: menu and play steps use the same draws.
    a, b = random.Random(7), random.Random(7)
    for i in range(200):
        action(a, i % 3 == 0)
        action(b, i % 5 == 0)
    assert a.random() == b.random()
    lines = [action(random.Random(i), i % 2 == 0) for i in range(500)]
    assert all(x.split()[0] in ("input", "input2") for x in lines)
    assert any(x.startswith("input lx=") for x in lines) and any(x.startswith("input2") for x in lines)
    print("ok")


if __name__ == "__main__":
    selftest() if sys.argv[1:] == ["--selftest"] else main()
