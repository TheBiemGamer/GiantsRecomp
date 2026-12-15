#!/usr/bin/env python3
"""Window shots of the portal screens at one window size: the portal prompt, the library's element
grid and carousel at the start of Story, then the pause menu and Settings.

    uw3_portal.py --size 3840x2160 --out <dir> [--bin <binary>] [-- game options]

One game in one functional slot. Each shot is the presented window (gamescope), <dir>/run/<name>.png.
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
    ap.add_argument("--size", default="3840x2160")
    ap.add_argument("--out", required=True)
    ap.add_argument("game_args", nargs="*")
    a = ap.parse_args()
    a.out = os.path.abspath(a.out)
    a.figures = smoke.make_figures(os.path.join(a.out, "figures"))
    a.av_limit, a.stall, a.load_wait = 50, 40, 240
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

        s.m.title_menu()
        shot("title")
        s.m.seek("Story", ("left",), 4)
        s.m.expect("a", "Choose_Save_Game_Slot_Title")
        s.m.seek("SG_Slot_(1)", ("up",), 4)
        s.m.expect("a", "UI_Difficulty_Title")
        s.m.press("a", wait=60)
        end = time.time() + a.load_wait
        i = 0
        while s.m.state()["page"] != smoke.GRID_PAGE:
            if time.time() > end:
                raise AssertionError(f"no library at the portal prompt: {s.m.state()}")
            s.ctl.cmd("input a 6")
            s.h.sleep(8)
            shot(f"prompt_{i}")
            i += 1
        s.h.sleep(3)
        shot("grid")
        s.grid_to("Fire")
        s.m.expect("a", smoke.CAROUSEL_PAGE)
        s.h.sleep(3)
        shot("carousel")
        s.m.seek("Eruptor", ("right",), 12, exact=False)
        s.pick_a()
        s.to_play()
        s.h.sleep(5)
        shot("play")
        s.m.pause_menu(tries=4)
        s.h.sleep(2)
        shot("pause")
        s.m.seek("Settings", ("right", "left"), 8)
        s.m.expect("a", smoke.SETTINGS_PAGE, wait=90)
        s.h.sleep(2)
        shot("settings")
    finally:
        with contextlib.suppress(Exception):
            s.close()
    print(f"{len(shots)} shots in {s.dir}")


if __name__ == "__main__":
    main()
