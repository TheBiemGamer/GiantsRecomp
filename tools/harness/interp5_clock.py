#!/usr/bin/env python3
"""Game speed with logic_30hz_interp on the host clock: frames, logic steps and logic time per wall second.
interp5_clock.py <out> <case>[,...]   cases: <fps> (frame_rate_limit), swing (limit alternates 50/144 every
0.5 s, like a variable refresh rate). Boots Level 213, waits until the
player stands in the level, then samples for 20 s. On the console: 30 logic steps and 1.0 logic s per wall s."""
import json, os, sys, time
sys.path.insert(0, os.path.dirname(__file__))
import common

out, cases = sys.argv[1], sys.argv[2].split(",")
os.makedirs(out, exist_ok=True)
res = {}
for case in cases:
    d = os.path.join(out, case); common.fresh_dir(d)
    sock = os.path.join(d, "ctl.sock")
    limit = 144 if case == "swing" else int(case)
    args = [f"--harness_socket={sock}", f"--user_data_root={common.user_data(f'interp5_clock_{case}')}",
            f"--frame_rate_limit={limit}", "--logic_30hz_interp=true"]
    with common.lock():
        g = common.Game(args, os.path.join(d, "log.txt"))
        try:
            c = common.Ctl(sock, g)
            t_end = time.time() + 300
            while time.time() < t_end and not (common.game_state(c)["player"] and common.game_state(c)["script_clock"]):
                time.sleep(1)
            time.sleep(10)  # past the level's first load hitches

            def sample():
                s = c.cmd("status")
                return time.time(), s["frame"], s["logic_ticks"], s["logic_s"]
            a = sample()
            while time.time() < a[0] + 20:
                if case == "swing":
                    c.cmd(f"set frame_rate_limit {50 if int(time.time() * 2) % 2 else 144}")
                time.sleep(0.5)
            b = sample()
        finally:
            g.stop()
    w = b[0] - a[0]
    res[case] = {"wall_s": round(w, 2), "fps": round((b[1] - a[1]) / w, 1), "logic_per_s": round((b[2] - a[2]) / w, 2),
                 "logic_s_per_s": round((b[3] - a[3]) / w, 3)}
    print(case, res[case], flush=True)
json.dump(res, open(os.path.join(out, "clock.json"), "w"), indent=1)
