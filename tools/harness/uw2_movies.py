#!/usr/bin/env python3
"""Window shots of the movies at one window size: the logos, the opening movie and a Skylander movie
(pause > Collections > Skylanders > Camo > Play Movie).

    uw2_movies.py --size 2560x1080 --out <dir> [--bin <binary>] [-- game options]

One game in one functional slot: boot with the logos on, title > Story > slot 1 > difficulty, the
opening movie, A until the portal prompt's library, Eruptor picked, then Camo's movie from
Collections and the carousel after it. Each shot is the presented window (gamescope), <dir>/<name>.png.
"""
import argparse
import contextlib
import functools
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common  # noqa: E402
import smoke  # noqa: E402


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bin", default=common.BIN)
    ap.add_argument("--size", default="2560x1080")
    ap.add_argument("--out", required=True)
    ap.add_argument("game_args", nargs="*")
    a = ap.parse_args()
    a.out = os.path.abspath(a.out)
    a.figures = smoke.make_figures(os.path.join(a.out, "figures"))
    a.av_limit, a.stall, a.load_wait = 50, 40, 240
    a.game_args = ["--skip_intro=false", *a.game_args]
    w, h = (int(v) for v in a.size.split("x"))
    common.Game = functools.partial(common.Game, size=(w, h))
    s = smoke.Session(a, "run", rom=common.front_end_rom())
    shots = []
    try:
        pid = None
        while not pid:
            pid = s.game.game_pid()
            time.sleep(0.2)
        env = dict(kv.split("=", 1) for kv in open(f"/proc/{pid}/environ", "rb").read().decode(errors="ignore").split("\0") if "=" in kv)
        env["PATH"] = os.environ["PATH"]

        def shot(name):
            s.ctl.cmd("pause")
            time.sleep(0.6)  # the presenter repaints the window with the paused frame
            path = os.path.join(s.dir, name + ".png")
            subprocess.run(["gamescopectl", "screenshot", path], env=env, capture_output=True, timeout=30)
            for _ in range(20):
                if os.path.exists(path) and os.path.getsize(path):
                    break
                time.sleep(0.25)
            s.ctl.cmd("resume")
            shots.append(path)
            print(name, s.m.state(), flush=True)

        # The logos: the Activision logo ends about 8 s after its first frame, the Toys for Bob one 10 s later.
        lit = time.time() + 120
        while s.h.poll()["frame"] < 60 and time.time() < lit:
            s.h.sleep(0.2)
        for i in range(8):
            shot(f"logo_{i}")
            s.h.sleep(2.5)
        s.m.title_menu()
        s.m.seek("Story", ("left",), 4)
        s.m.expect("a", "Choose_Save_Game_Slot_Title")
        s.m.seek("SG_Slot_(1)", ("up",), 4)
        s.m.expect("a", "UI_Difficulty_Title")
        s.m.press("a", wait=60)
        for i in range(8):
            s.h.sleep(4)
            shot(f"opening_{i}")
        end = time.time() + a.load_wait
        while s.m.state()["page"] != smoke.GRID_PAGE:
            if time.time() > end:
                raise AssertionError(f"no library at the portal prompt: {s.m.state()}")
            s.ctl.cmd("input a 6")
            s.h.sleep(8)
        s.carousel_pick("Fire", "Eruptor")
        s.to_play()
        s.h.sleep(5)
        s.pause_item("Collections", "UI_Paused_Collection")
        s.m.seek("Skylanders", ("down", "right", "up", "left"), 6)
        s.m.expect("a", smoke.GRID_PAGE)
        s.m.expect("a", smoke.CAROUSEL_PAGE)
        s.m.seek("Camo", ("right",), 6, exact=False)
        shot("collection")
        s.m.press("a", wait=30)
        for i in range(3):
            s.h.sleep(2.5)
            shot(f"skylander_{i}")
        s.h.sleep(8)
        shot("collection_after")
        movies = [line.strip() for line in open(s.log, errors="replace") if "movie" in line.lower()]
        print("\n".join(movies[-40:]))
    finally:
        with contextlib.suppress(Exception):
            s.close()
    print(f"{len(shots)} shots in {s.dir}")


if __name__ == "__main__":
    main()
