#!/usr/bin/env python3
"""Stick, button and deadzone checks in Level 213 gameplay, through the control socket.

Usage: input2_probe.py <figure.dump> <out-dir> watch|move|rumble [buttons=x,a] [game options...]
  watch: write-watches the game's stick deadzones (0x82656630, 12 bytes) from boot to 150 s of
         gameplay with walking and attacks, then prints the hits and the values.
  move:  at gameplay, holds each pad input for 30 guest frames and prints the player's
         horizontal displacement and direction. Extra game options go to the game, for example
         --pad_bind_a=x. buttons= sets the button tests after the stick tests (default a,x).
  rumble: plays level213_walk_attack.txt for 180 s of gameplay with debug logging; the SDK logs
         each rumble call to <out-dir>/game.log with the game's and the sent motor values.
A functional run in a game slot, with its own save folder seeded from ~/.local/share/giantsrecomp.
"""
import math
import os
import shutil
import struct
import sys

import common

DEADZONES = 0x82656630
GAMEPLAY_FRAME = 80 * 30  # 80 s at 30 FPS: Spyro stands in Level 213
STICK_TESTS = ["none", "ly=0.08", "ly=0.12", "ly=0.20", "ly=0.5", "lx=0.5",
               "lx=0.35355+ly=0.35355", "lx=-0.35355+ly=0.35355"]


def hold(ctl, spec, frames=30):
    ctl.cmd("input none")
    ctl.cmd("step 30")  # settle: let a previous move or attack finish
    p0 = common.player_position(ctl)
    ctl.cmd(f"input {spec}")
    ctl.cmd(f"step {frames}")
    p1 = common.player_position(ctl)
    ctl.cmd("input none")
    dx, dz = p1[0] - p0[0], p1[2] - p0[2]
    return math.hypot(dx, dz), math.degrees(math.atan2(dz, dx)), p1[1] - p0[1]


def main():
    fig, out, mode, extra = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
    buttons = ["a", "x"]
    if extra and extra[0].startswith("buttons="):
        buttons = extra.pop(0)[len("buttons="):].split(",")
    if mode == "rumble":
        extra += ["--log_level=debug", f"--log_file={os.path.abspath(out)}/game.log",
                  "--harness_script=" + open(os.path.join(common.ROOT, "tools/harness/level213_walk_attack.txt")).read().strip()]
    common.fresh_dir(out)
    shutil.copy(fig, os.path.join(out, "figure.dump"))
    ud = common.user_data("input2_" + os.path.basename(out.rstrip("/")),
                          seed=os.path.expanduser("~/.local/share/giantsrecomp"))
    sock = os.path.join(out, "harness.sock")
    args = [f"--user_data_root={ud}", f"--portal_figure={out}/figure.dump", f"--harness_socket={sock}",
            "--frame_rate_limit=30", "--harness_fps=30", "--resolution_scale=1", "--harness_start_paused",
            "--harness_exit=600", *extra]
    with common.lock():
        game = common.Game(args, os.path.join(out, "log.txt"))
        try:
            ctl = common.Ctl(sock, game)
            if mode == "rumble":
                ctl.run_to(GAMEPLAY_FRAME + 180 * 30)
            elif mode == "watch":
                print("start", struct.unpack(">3f", ctl.peek(DEADZONES, 12)))
                ctl.cmd(f"watch {DEADZONES:x} 12")
                ctl.run_to(GAMEPLAY_FRAME)
                for spec in ["up", "a", "left", "x", "down", "b", "right", "y"] * 4:
                    ctl.cmd(f"input {spec}")
                    ctl.cmd("step 60")
                ctl.cmd("input none")
                ctl.run_to(GAMEPLAY_FRAME + 150 * 30)
                print("hits", ctl.cmd("hits"))
                print("end", struct.unpack(">3f", ctl.peek(DEADZONES, 12)))
            else:
                ctl.run_to(GAMEPLAY_FRAME)
                print("deadzones", struct.unpack(">3f", ctl.peek(DEADZONES, 12)))
                for spec in STICK_TESTS + buttons:
                    dist, angle, dy = hold(ctl, spec)
                    print(f"{spec:24s} moved {dist:7.3f} ft  direction {angle:7.1f} deg  dy {dy:6.3f}")
                # Positive control for the watch mode: the player's position is written every frame.
                players = common._list_items(ctl, ctl.u32(ctl.u32(common.ACTOR_SETS_ROOT) + 0x1C))
                ctl.cmd(f"watch {players[0] + common.ACTOR_POS:x} 12")
                ctl.cmd("input up")
                ctl.cmd("step 10")
                print("position watch hits", ctl.cmd("hits")["total"])
        finally:
            game.stop()


if __name__ == "__main__":
    main()
