#!/usr/bin/env python3
"""INTERP1 probe: per-frame eye, player and shots in lockstep for GIANTS_INTERP modes.
interp_shots.py <out> <fps> <start_frame> <modes,comma> [nshots]"""
import json, os, shutil, struct, sys
sys.path.insert(0, os.path.dirname(__file__))
import common

REGISTRY, VPS_META = 0x826F429C, 0x82671378
out, fps, start, modes = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4].split(",")
nshots = int(sys.argv[5]) if len(sys.argv) > 5 else 16
os.makedirs(out, exist_ok=True)
res = {}
for mode in modes:
    d = os.path.join(out, f"m{mode}"); common.fresh_dir(d)
    sock = os.path.join(d, "ctl.sock")
    user = common.user_data(f"interp_m{mode}")
    shutil.copy(os.path.join(common.ROOT, "out/figure.src.dump"), os.path.join(d, "figure.dump"))
    args = [f"--harness_socket={sock}", f"--user_data_root={user}", f"--portal_figure={os.path.join(d, 'figure.dump')}",
            "--harness_lockstep", "--harness_start_paused", f"--harness_fps={fps}", "--frame_rate_limit=1000",
            "--harness_lockstep_stall_ms=20", "--game_clock_log=true"] + os.environ.get("INTERP_EXTRA", "").split()
    os.environ["GIANTS_INTERP"] = mode
    with common.lock():
        g = common.Game(args, os.path.join(d, "log.txt"))
        try:
            c = common.Ctl(sock, g)
            c.run_to(start)
            u = c.u32
            lst = u(u(REGISTRY) + 0x34)
            vps = u(u(lst + 0x14) + 4 * u(u(VPS_META) + 0x48))
            t = u(u(u(u(u(vps + 8) + 0x14)) + 0x1C) + 0x30)
            # Walk and turn the camera so both the player and the eye move.
            c.cmd(f"input left {nshots + 400}")
            c.cmd("step 120")
            rows = []
            for i in range(nshots):
                c.cmd("step 1")
                eye = struct.unpack(">3f", c.peek(t + 0x110, 12))
                view = struct.unpack(">16f", c.peek(t + 0xA0, 64))
                p = common.player_position(c)
                shot = os.path.join(d, f"s{i:02d}.ppm")
                c.cmd(f"shot {shot}")
                rows.append({"i": i, "eye": eye, "player": p, "view": view})
            res[mode] = rows
            json.dump(rows, open(os.path.join(d, "rows.json"), "w"))
            # Latency: stop, settle, then turn the camera; count frames until the rendered view changes.
            c.cmd("input none 1"); c.cmd("step 90")
            lat = {}
            for name, inp in (("cam", "cright"), ("walk", "right")):
                v0, p0 = c.peek(t + 0xA0, 64), common.player_position(c)
                c.cmd(f"input {inp} 40")
                for k in range(1, 16):
                    c.cmd("step 1")
                    if "view_" + name not in lat and c.peek(t + 0xA0, 64) != v0: lat["view_" + name] = k
                    if "player_" + name not in lat and common.player_position(c) != p0: lat["player_" + name] = k
                c.cmd("input none 1"); c.cmd("step 90")
            res[mode + "_latency_frames"] = lat
            json.dump({"latency_frames": lat}, open(os.path.join(d, "latency.json"), "w"))
            c.cmd("input left 1200")
            c.cmd("step 1300")  # let the log print module timings
        finally:
            g.stop()
            shutil.copy(os.path.join(common.ROOT, "out/build/rel/logs/giantsrecomp_001.log"), os.path.join(d, "game.log"))
json.dump(res, open(os.path.join(out, "shots.json"), "w"), indent=1)
for mode, rows in [(k, v) for k, v in res.items() if isinstance(v, list)]:
    print("mode", mode)
    for a, b in zip(rows, rows[1:]):
        de = sum((x - y) ** 2 for x, y in zip(a["eye"], b["eye"])) ** .5
        dp = sum((x - y) ** 2 for x, y in zip(a["player"], b["player"])) ** .5 if a["player"] and b["player"] else -1
        print(f"  {b['i']:2d} eye step {de:.4f} m  player step {dp:.4f} m")
