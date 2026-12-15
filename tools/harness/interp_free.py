#!/usr/bin/env python3
"""INTERP1 probe: free-running (host clock, uncapped) frame rate and module cost per GIANTS_INTERP mode."""
import os, shutil, sys, time
sys.path.insert(0, os.path.dirname(__file__))
import common
out = sys.argv[1]; specs = sys.argv[2:]  # mode:extra-args
for spec in specs:
    mode, _, extra = spec.partition(":")
    d = os.path.join(out, f"m{mode}"); common.fresh_dir(d)
    sock = os.path.join(d, "ctl.sock")
    shutil.copy(os.path.join(common.ROOT, "out/figure.src.dump"), os.path.join(d, "figure.dump"))
    args = [f"--harness_socket={sock}", f"--user_data_root={common.user_data('interp_free' + mode)}",
            f"--portal_figure={os.path.join(d, 'figure.dump')}", "--frame_rate_limit=1000", "--game_clock_log=true"] + extra.split()
    os.environ["GIANTS_INTERP"] = mode
    logs = os.path.join(common.ROOT, "out/build/rel/logs")
    before = set(os.listdir(logs))
    with common.lock():
        g = common.Game(args, os.path.join(d, "log.txt"))
        try:
            c = common.Ctl(sock, g)
            t0 = time.time()
            while time.time() - t0 < 300 and not common.player_position(c):
                time.sleep(2)
            time.sleep(20)
            c.cmd("input left 3000")
            f0, w0 = c.cmd("status")["frame"], time.time()
            time.sleep(30)
            f1, w1 = c.cmd("status")["frame"], time.time()
            print(mode, extra, f"{(f1 - f0) / (w1 - w0):.1f} presented FPS", flush=True)
            c.cmd(f"shot {os.path.join(d, 'end.ppm')}")
        finally:
            g.stop()
    new = sorted(set(os.listdir(logs)) - before)
    if new: shutil.copy(os.path.join(logs, new[-1]), os.path.join(d, "game.log"))
