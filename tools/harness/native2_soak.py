#!/usr/bin/env python3
"""Soak one level on the host clock: walk/attack loop, RSS and VRAM every 10 s, stall check, shots every 60 s.
soak.py <out> <level> <minutes> [game options...]"""
import json, os, re, shutil, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common, capture, levels

out, level, minutes = os.path.abspath(sys.argv[1]), sys.argv[2], float(sys.argv[3])
extra = sys.argv[4:]
out = common.fresh_dir(out)
sock = os.path.join(out, "ctl.sock")
shutil.copy(capture.DEFAULT_FIGURE, os.path.join(out, "figure.dump"))
os.makedirs(levels.ROOT / "out/compat", exist_ok=True)
farm = levels.rom_farm(level, levels.ROOT / "out/compat")
user = common.user_data("native2-soak-" + os.path.basename(out))
args = [f"--harness_socket={sock}", f"--user_data_root={user}",
        f"--cache_root={os.path.join(common.ROOT, 'out/shader-cache')}", f"--game_data_root={farm}",
        "--portal_mode=software", f"--portal_figure={os.path.join(out, 'figure.dump')}",
        f"--log_file={os.path.join(out, 'game.log')}", "--log_level=debug",
        f"--harness_frametimes={os.path.join(out, 'frametimes.txt')}", *extra]
walk = [s for s in capture.parse_script(open(os.path.join(common.ROOT, "tools/harness/level213_walk_attack.txt")).read().strip(), 30) if s[0] != "none"][:24]


def mem(pid):
    rss = int(re.search(r"VmRSS:\s+(\d+)", open(f"/proc/{pid}/status").read())[1]) // 1024
    vram = 0
    for fd in os.listdir(f"/proc/{pid}/fdinfo"):
        try:
            m = re.search(r"drm-memory-vram:\s+(\d+)", open(f"/proc/{pid}/fdinfo/{fd}").read())
            vram = max(vram, int(m[1]) // 1024) if m else vram
        except OSError:
            pass
    return rss, vram


samples, r = [], {"level": level, "notes": []}
with common.lock():
    game = common.Game(args, os.path.join(out, "stdout.txt"))
    try:
        ctl = common.Ctl(sock, game)
        t0 = time.time()
        while common.player_position(ctl) is None:
            time.sleep(1)
            if time.time() - t0 > 240: raise TimeoutError("no player")
        r["player_s"] = round(time.time() - t0, 1)
        pid = game.game_pid()
        start, end = time.time(), time.time() + minutes * 60
        i, last_frame, last_change, next_sample, next_shot, max_stall = 0, -1, time.time(), 0, 0, 0
        step_end = 0
        while time.time() < end:
            now = time.time()
            if not game.alive(): raise RuntimeError("game exited")
            if now >= step_end:
                pad, frames = walk[i % len(walk)]; i += 1
                ctl.cmd(f"input {pad} {frames}"); step_end = now + frames / 30
            f = ctl.cmd("status")["frame"]
            if f != last_frame: last_frame, last_change = f, now
            max_stall = max(max_stall, now - last_change)
            if now - last_change > 30: raise RuntimeError(f"stall: no frame for 30 s at frame {f}")
            if now >= next_sample:
                rss, vram = mem(pid); samples.append((round(now - start), f, rss, vram)); next_sample = now + 10
            if now >= next_shot:
                ctl.cmd(f"shot {out}/m{int((now - start) // 60):02d}.ppm 640"); next_shot = now + 60
            time.sleep(0.2)
        r["ok"] = True
        ctl.cmd("pause")
        try: ctl.cmd("quit")
        except Exception: pass
    except Exception as e:
        r["ok"] = False; r["error"] = str(e)
    finally:
        deadline = time.time() + 30
        while game.alive() and time.time() < deadline: time.sleep(0.5)
        r["exit_code"] = game.proc.poll()
        game.stop()
r["max_stall_s"] = round(max_stall, 2) if "max_stall" in dir() else None
r["samples"] = samples
if samples:
    r["rss_mb"] = [samples[0][2], samples[-1][2], max(s[2] for s in samples)]
    r["vram_mb"] = [samples[0][3], samples[-1][3], max(s[3] for s in samples)]
    r["frames"] = samples[-1][1] - samples[0][1]
log = open(os.path.join(out, "game.log"), errors="replace").read()
r["log_errors"] = len(re.findall(r"\] \[(error|critical)\]", log))
r["log_warnings"] = len(re.findall(r"\] \[warning\]", log))
r["fatal"] = [m for m in re.findall(r".*(?:invalid or unregistered|Crash:|access violation|assert).*", log)][:5]
json.dump(r, open(os.path.join(out, "soak.json"), "w"), indent=1)
for f in os.listdir(out):
    if f.endswith(".ppm"):
        p = os.path.join(out, f); w, h, rgb = common.read_ppm(p); common.write_png(p[:-4] + ".png", w, h, rgb); os.remove(p)
print({k: v for k, v in r.items() if k != "samples"})
