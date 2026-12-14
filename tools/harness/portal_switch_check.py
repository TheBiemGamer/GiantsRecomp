#!/usr/bin/env python3
"""Switches Portal mode software -> hybrid -> software in Level 213 play and checks the Skylander stays.

Usage: portal_switch_check.py <figure.dump> <out-dir>
After each switch: the player actor still exists, walks when the stick is held, and a shot goes to
<out-dir>. Exit 1 if the player is gone or does not walk. Seeded from ~/.local/share/giantsrecomp.
"""
import math
import os
import shutil
import sys

import common
import health

GAMEPLAY_FRAME = 80 * 30  # 80 s at 30 FPS: the Skylander stands in Level 213


def walk(ctl, ly):
    ctl.cmd("input none")
    ctl.cmd("step 30")
    p0 = common.player_position(ctl)
    ctl.cmd(f"input ly={ly}")
    ctl.cmd("step 45")
    p1 = common.player_position(ctl)
    ctl.cmd("input none")
    if p0 is None or p1 is None:
        return None
    return math.hypot(p1[0] - p0[0], p1[2] - p0[2])


def main():
    fig, out = sys.argv[1], sys.argv[2]
    common.fresh_dir(out)
    shutil.copy(fig, os.path.join(out, "figure.dump"))
    ud = common.user_data("portal_switch", seed=os.path.expanduser("~/.local/share/giantsrecomp"))
    sock = os.path.join(out, "harness.sock")
    args = [f"--user_data_root={ud}", f"--portal_figure={out}/figure.dump", f"--harness_socket={sock}",
            "--frame_rate_limit=30", "--harness_fps=30", "--resolution_scale=1", "--harness_start_paused",
            "--harness_exit=600", "--log_level=debug", f"--log_file={os.path.abspath(out)}/game.log"]
    failed = False
    with common.lock():
        game = common.Game(args, os.path.join(out, "log.txt"))
        try:
            ctl = common.Ctl(sock, game)
            ctl.run_to(GAMEPLAY_FRAME)
            for n, mode in enumerate(["start", "hybrid", "software"]):
                if mode != "start":
                    ctl.cmd(f"set portal_mode {mode}")
                    ctl.cmd("step 90")  # 3 s: long enough for the game to see an empty portal
                dist = walk(ctl, -1.0 if n % 2 else 1.0)  # back and forth, so a wall never stops the walk
                health.shot(ctl, os.path.join(out, f"{n}_{mode}.png"))
                ok = dist is not None and dist > 1.0
                failed |= not ok
                print(f"{mode:9s} player {'present' if dist is not None else 'GONE'}  walked "
                      f"{dist if dist is not None else 0:.2f}  {'PASS' if ok else 'FAIL'}")
        finally:
            game.stop()
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
