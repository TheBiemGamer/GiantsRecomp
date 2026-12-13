#!/usr/bin/env python3
"""Level 213 run with the perf readout: compares the readout's FPS with the harness frame count.

Usage: perfhud_run.py <run name> <seconds> [--from s] [--every s] [--shots s,s,...] [--timing] [game options]
Every --every seconds after --from it reads the readout text from guest memory and the harness
frame count; prints both FPS figures and their ratio. Shots go to out/perfhud/<run>/.
Without --perf_overlay=true in the game options it only measures the harness FPS (readout off).
"""
import argparse, json, os, re, shutil, statistics, sys, time

sys.path.insert(0, os.path.dirname(__file__))
import common

ap = argparse.ArgumentParser()
ap.add_argument("name")
ap.add_argument("seconds", type=float)
ap.add_argument("--from", dest="start", type=float, default=60)
ap.add_argument("--every", type=float, default=2)
ap.add_argument("--shots", default="")
ap.add_argument("--timing", action="store_true")
ap.add_argument("--figure", default=os.path.join(common.ROOT, "out/perfhud/figure.dump"))
a, game_args = ap.parse_known_args()

out = os.path.join(common.ROOT, "out/perfhud", a.name)
common.fresh_dir(out)
sock, log = f"{out}/ctl.sock", f"{out}/game.log"
args = ["--portal_mode", "software", "--portal_figure", a.figure, "--harness_socket", sock,
        "--log_file", log, "--harness_exit", str(int(a.seconds) * 10),  # guest seconds at the assumed 30 FPS: never before our own stop
        "--user_data_root", os.path.join(common.ROOT, "out/userdata", "perfhud_" + a.name), *game_args]
shots = sorted(float(x) for x in a.shots.split(",") if x)


def text_addr():
    m = re.search(r"perf_readout: sprite \w+ under \w+, text (\w+)", open(log, errors="replace").read())
    return int(m.group(1), 16) if m else None


def readout(ctl, addr):
    raw = ctl.peek(addr, 96)
    s = "".join(chr(int.from_bytes(raw[i:i + 2], "big")) for i in range(0, 96, 2))
    return s.split("\0")[0]


rows = []
with common.lock(timing=a.timing):
    game = common.Game(args, f"{out}/stdout.txt")
    try:
        ctl = common.Ctl(sock, game)
        t0 = time.monotonic()
        last = None
        while (t := time.monotonic() - t0) < a.seconds and game.alive():
            while shots and t >= shots[0]:
                ctl.cmd(f"shot {out}/t{int(shots.pop(0))}.ppm")
            if t >= a.start:
                frame = ctl.cmd("status")["frame"]
                now = time.monotonic()
                addr = text_addr()
                text = readout(ctl, addr) if addr else ""
                if last:
                    fps = (frame - last[0]) / (now - last[1])
                    m = re.match(r"(\d+) FPS", text)
                    rows.append({"t": round(t, 1), "harness_fps": round(fps, 1), "text": text,
                                 "readout_fps": int(m.group(1)) if m else None})
                    print(json.dumps(rows[-1]), flush=True)
                last = (frame, now)
            time.sleep(a.every if t >= a.start else 1)
        crashed = not game.alive()
    finally:
        game.stop()

for p in os.listdir(out):
    if p.endswith(".ppm"):
        w, h, rgb = common.read_ppm(f"{out}/{p}")
        common.write_png(f"{out}/{p[:-4]}.png", w, h, rgb)
        os.remove(f"{out}/{p}")
hf = [r["harness_fps"] for r in rows]
rf = [r["readout_fps"] for r in rows if r["readout_fps"] is not None]
summary = {"run": a.name, "samples": len(rows), "harness_fps": round(statistics.mean(hf), 2) if hf else None,
           "readout_fps": round(statistics.mean(rf), 2) if rf else None, "crashed": crashed,
           "access_violations": open(log, errors="replace").read().count("ccess violation")}
if hf and rf:
    summary["ratio"] = round(summary["readout_fps"] / summary["harness_fps"], 3)
json.dump({"summary": summary, "rows": rows}, open(f"{out}/result.json", "w"), indent=1)
print(json.dumps(summary))
