#!/usr/bin/env python3
"""Host-clock route: front end -> new game -> intro cutscene -> Level 213, walk/attack.
Shots every 0.5 s (480 px), frame times, debug log. cold.py <out> <cache_root> <mesa_cache> [game options...]"""
import json, os, shutil, sys, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common, capture

out, cache_root, mesa = (os.path.abspath(p) for p in sys.argv[1:4])
extra = sys.argv[4:]
out = common.fresh_dir(out)
os.makedirs(cache_root, exist_ok=True)
os.makedirs(mesa, exist_ok=True)
os.environ["MESA_SHADER_CACHE_DIR"] = mesa
shots = os.path.join(out, "shots"); os.makedirs(shots)
sock = os.path.join(out, "ctl.sock")
shutil.copy(capture.DEFAULT_FIGURE, os.path.join(out, "figure.dump"))
user = common.user_data("native2-" + os.path.basename(out))
args = [f"--harness_socket={sock}", f"--user_data_root={user}", f"--cache_root={cache_root}",
        f"--game_data_root={common.front_end_rom()}", "--portal_mode=software",
        f"--portal_figure={os.path.join(out, 'figure.dump')}", "--log_level=debug",
        f"--log_file={os.path.join(out, 'game.log')}",
        f"--harness_frametimes={os.path.join(out, 'frametimes.txt')}", "--harness_exit=600", *extra]
walk = capture.parse_script(open(os.path.join(common.ROOT, "tools/harness/level213_walk_attack.txt")).read().strip(), 30)
walk = [s for s in walk if s[0] != "none"][:24]

events, t0 = {}, None
def mark(name, ctl):
    events[name] = {"t": round(time.time() - t0, 2), "frame": ctl.cmd("status")["frame"]}
    print(name, events[name], flush=True)

with common.lock(timing=True):
    game = common.Game(args, os.path.join(out, "stdout.txt"))
    try:
        ctl = common.Ctl(sock, game)
        t0 = time.time(); mark("socket", ctl)
        n, next_shot = 0, t0
        def tick(until):
            """Shoot every 0.5 s until wall time `until`."""
            global n, next_shot
            while time.time() < until:
                if time.time() >= next_shot:
                    try:
                        ctl.cmd(f"shot {shots}/s{n:04d}_{time.time()-t0:07.2f}.ppm 480", timeout=10)
                    except Exception as e:
                        print("shot fail", n, e, flush=True)
                    n += 1; next_shot += 0.5
                time.sleep(0.02)
        while ctl.cmd("status")["frame"] < 2100:
            tick(time.time() + 0.5)
            if time.time() - t0 > 180: raise TimeoutError("no title")
        mark("title", ctl)
        for _ in range(4):
            ctl.cmd("input a 6"); tick(time.time() + 6)
        ctl.cmd("input a 6"); mark("accept", ctl)
        while common.player_position(ctl) is None:
            tick(time.time() + 1)
            if time.time() - t0 > 420: raise TimeoutError("no player")
        mark("player", ctl)
        tick(time.time() + 75); mark("walk", ctl)
        for pad, frames in walk:
            ctl.cmd(f"input {pad} {frames}"); tick(time.time() + frames / 30)
        mark("end", ctl)
        ctl.cmd("quit")
    except Exception as e:
        print("ERROR", e, flush=True); events["error"] = str(e)
    finally:
        deadline = time.time() + 30
        while game.alive() and time.time() < deadline: time.sleep(0.5)
        events["exit_code"] = game.proc.poll()
        game.stop()
json.dump(events, open(os.path.join(out, "events.json"), "w"), indent=1)
for f in sorted(os.listdir(shots)):
    if f.endswith(".ppm"):
        p = os.path.join(shots, f); w, h, rgb = common.read_ppm(p)
        common.write_png(p[:-4] + ".png", w, h, rgb); os.remove(p)
print("done", events)
