#!/usr/bin/env python3
"""Functional run in lockstep: presses and shots at guest frames, so a busy machine cannot move them.

Usage: load2_probe.py --out <dir> [--front-end] --events 300:press:y,420:shot,... --until <frame>
       [--extra "<game flags>"]
Events: <frame>:press:<button>[:<frames>] or <frame>:shot. Writes <dir>/log.txt, <dir>/f<frame>.ppm,
<dir>/frames.csv (frame, script clock, first player position) and <dir>/user (the save folder).
"""
import argparse
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common  # noqa: E402


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--out", required=True)
    p.add_argument("--front-end", action="store_true")
    p.add_argument("--events", default="")
    p.add_argument("--until", type=int, required=True)
    p.add_argument("--figure", default=os.path.join(common.ROOT, "out/load1/figure.src.dump"))
    p.add_argument("--extra", default="")
    a = p.parse_args()
    out = common.fresh_dir(os.path.abspath(a.out))
    user = os.path.join(out, "user")
    os.makedirs(user)
    figure = os.path.join(out, "figure.dump")
    shutil.copy(a.figure, figure)
    events = []
    for item in filter(None, a.events.split(",")):
        f = item.split(":")
        events.append((int(f[0]), f[1], f[2:]))
    events.sort(key=lambda e: e[0])
    sock = os.path.join(out, "ctl.sock")
    data = common.front_end_rom() if a.front_end else os.path.join(common.ROOT, "rom")
    args = [f"--game_data_root={data}", f"--user_data_root={user}", f"--portal_figure={figure}",
            f"--harness_socket={sock}", "--harness_start_paused",
            f"--log_file={os.path.join(out, 'log.txt')}"] + a.extra.split()
    rows = ["frame,script_clock,player"]
    with common.lock():
        game = common.Game(args, os.path.join(out, "stdout.txt"))
        try:
            ctl = common.Ctl(sock, game)
            for frame, kind, rest in events + [(a.until, "end", [])]:
                ctl.run_to(frame)
                st = common.game_state(ctl)
                rows.append(f"{frame},{st['script_clock']},{st['player']}")
                if kind == "press":
                    ctl.cmd(f"input {rest[0]} {rest[1] if len(rest) > 1 else 3}")
                elif kind == "shot":
                    ctl.cmd(f"shot {os.path.join(out, f'f{frame:06d}.ppm')} 640")
        finally:
            game.stop()
    open(os.path.join(out, "frames.csv"), "w").write("\n".join(rows) + "\n")
    print(out)


if __name__ == "__main__":
    main()
