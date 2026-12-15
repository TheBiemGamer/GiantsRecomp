#!/usr/bin/env python3
"""Time from a library swap until the new figure walks, per frame rate limit.

    fps_swap.py <out.json> <rate>:<Element>/<Figure>,... [reps=3] [-- game options]

Boots Level 213 with Eruptor picked (smoke.py recovery). For each rate:figure entry and rep it swaps
through pause > Skylanders, holds the stick forward as soon as the menus close, and records, from the
A that closes the menus, the wall time until player 2's join prompt is gone (prompt_s) and the wall
time, game frames and level-clock seconds until the player is 1 m from where it first stood, and a
trace of the menu page and position every 0.25 s. The level clock stands still while the new figure
appears (the join prompt shows), so game_s covers only the time after that.
Figures in the library: Spyro (Magic), Eruptor (Fire), Crusher (Earth Giant).
"""
import argparse
import json
import math
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import blank_figure  # noqa: E402
import common  # noqa: E402
import smoke  # noqa: E402

TIMEOUT = 20


def figures(path):
    smoke.make_figures(path)
    open(os.path.join(path, "crusher.dump"), "wb").write(blank_figure.blank(102))
    return path


def game_clock(ctl, clk):
    return struct.unpack(">f", ctl.peek(clk + common.ACTOR_SCRIPT_TIMER, 4))[0]


def page(s):
    """The open page, or None while the menus are being freed and their reads fail."""
    try:
        return s.m.state()["page"]
    except RuntimeError:
        return None


def swap_and_walk(s, rate, element, figure):
    s.to_play()
    s.set_fps(rate)
    # Forward from the spawn is open floor for about 7 m; a wall stops a player that walked on from elsewhere.
    s.ctl.cmd(f"poke {s.player() + common.ACTOR_POS:x} " + struct.pack(">3f", smoke.SPAWN[0], smoke.SPAWN[1] + 0.3, smoke.SPAWN[2]).hex())
    s.h.sleep(2)
    f0, t0 = s.h.poll()["frame"], time.time()
    s.h.sleep(1.5)
    fps = (s.h.poll()["frame"] - f0) / (time.time() - t0)
    s.pause_item("Skylanders", smoke.GRID_PAGE)
    s.grid_to(element)
    s.m.expect("a", smoke.CAROUSEL_PAGE)
    s.m.seek(figure, ("right",), 12, exact=False)
    clk = smoke.clock_actor(s.ctl)
    # The clock starts at the A that closes the menus: pick_a's 90-frame wait would start it later at 30 FPS.
    t0, f0, c0 = time.time(), s.h.poll()["frame"], game_clock(s.ctl, clk)
    s.ctl.cmd("input a 4")
    # The menus close through a moment with no page before the join prompt shows.
    while page(s) != "PortalPrompt_AtoJoin":
        if time.time() - t0 > 5:
            raise AssertionError(f"A on the figure gave page {page(s)!r}")
        time.sleep(0.02)
    s.ctl.cmd(f"input ly=1.0 {TIMEOUT * max(rate, 30) * 2}")
    start, moved, prompt, trace = None, None, None, []
    while time.time() - t0 < TIMEOUT:
        p = common.player_position(s.ctl)
        pg = page(s)
        if prompt is None and pg == "":
            prompt = time.time() - t0
        if not trace or time.time() - t0 > trace[-1][0] + 0.25:
            trace.append((round(time.time() - t0, 2), pg, p and [round(x, 2) for x in p]))
        if p:
            start = start or p
            if math.hypot(p[0] - start[0], p[2] - start[2]) >= 1.0:
                moved = (time.time() - t0, s.h.poll()["frame"] - f0, game_clock(s.ctl, clk) - c0)
                break
        time.sleep(0.01)
    s.ctl.cmd("input none")
    s.h.sleep(1)
    s.figure = figure
    r = {"rate": rate, "fps": round(fps), "figure": figure, "prompt_s": prompt and round(prompt, 3), "trace": trace}
    if moved:
        r.update(wall_s=round(moved[0], 3), frames=moved[1], game_s=round(moved[2], 3))
    else:
        s.shot(f"stuck_{rate}_{figure}_{int(t0)}")
    return r


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out")
    ap.add_argument("plan")
    ap.add_argument("reps", nargs="?", default="reps=3")
    argv = sys.argv[1:]
    cut = argv.index("--") if "--" in argv else len(argv)
    p = ap.parse_args(argv[:cut])
    reps = int(p.reps.split("=")[1])
    plan = [(int(r), *f.split("/")) for r, f in (x.split(":") for x in p.plan.split(","))]
    out_dir = os.path.join(common.ROOT, "out/fps_swap", time.strftime("%Y%m%d-%H%M%S"))
    a = argparse.Namespace(out=out_dir, bin=common.BIN, game_args=argv[cut + 1:], av_limit=50, stall=25, load_wait=240,
                           high_fps=120)
    os.makedirs(out_dir, exist_ok=True)
    a.figures = figures(os.path.join(out_dir, "figures"))
    cur, results = [None], []
    try:
        s = smoke.recover(a, 0, cur)
        for rate, element, figure in plan:
            for _ in range(reps):
                # A swap to the figure already on the portal changes nothing: go through another first.
                if s.figure == figure:
                    other = ("Fire", "Eruptor") if figure != "Eruptor" else ("Magic", "Spyro")
                    swap_and_walk(s, rate, *other)
                r = swap_and_walk(s, rate, element, figure)
                print(json.dumps(r), flush=True)
                results.append(r)
    finally:
        if cur[0]:
            cur[0].close()
        json.dump(results, open(p.out, "w"), indent=1)


if __name__ == "__main__":
    main()
