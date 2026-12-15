#!/usr/bin/env python3
"""INTERP2: frames around the player's spawn in Level 213, for a smear check at a level start.
interp2_spawn.py <out> <mode> [from_frame] (mode 0 = logic_30hz_interp off, 3 = on): steps one frame at a time from from_frame (60 Hz) until the
player's game actor matrix (+0x28) leaves the origin; keeps shots of the 4 frames before and 12 after."""
import os, shutil, struct, sys
sys.path.insert(0, os.path.dirname(__file__))
import common

out, mode = sys.argv[1], sys.argv[2]
start = int(sys.argv[3]) if len(sys.argv) > 3 else 2500
common.fresh_dir(out)
sock = os.path.join(out, "ctl.sock")
shutil.copy(os.path.join(common.ROOT, "out/figure.src.dump"), os.path.join(out, "figure.dump"))
args = [f"--harness_socket={sock}", f"--user_data_root={common.user_data('interp2_spawn')}",
        f"--portal_figure={os.path.join(out, 'figure.dump')}", "--harness_lockstep", "--harness_start_paused",
        "--harness_fps=60", "--frame_rate_limit=1000", "--harness_lockstep_stall_ms=20",
        f"--logic_30hz_interp={'false' if mode == '0' else 'true'}"]

def player_xyz(c):
    try:
        lst = c.u32(c.u32(common.ACTOR_SETS_ROOT) + 0x1C)
        items = common._list_items(c, lst)
        if not items: return None
        ga = c.u32(items[0] + 0xF4)
        m = c.u32(ga + 0x28) if ga else 0
        return struct.unpack(">3f", c.peek(m + 0x30, 12)) if m else None
    except RuntimeError:
        return None

with common.lock():
    g = common.Game(args, os.path.join(out, "log.txt"))
    try:
        c = common.Ctl(sock, g)
        c.run_to(start)
        ring, after = [], None
        for i in range(4000):
            c.cmd("step 1")
            f = c.cmd("status")["frame"]
            path = os.path.join(out, f"f{f}.ppm")
            c.cmd(f"shot {path}")
            ring.append(path)
            p = player_xyz(c)
            if after is None and p and any(abs(v) > 1 for v in p):
                after = 12
                print("spawn frame", f, p)
            if after is not None:
                after -= 1
                if after == 0: break
            elif len(ring) > 4:
                os.remove(ring.pop(0))
    finally:
        g.stop()
