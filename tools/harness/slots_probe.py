#!/usr/bin/env python3
"""Do N functional games fit at once? Inside one timing slot, runs 1 to 3 Level 213 games side by
side with the walk/attack input, and prints per scenario: guest fps and frame-time p99 of each
game over guest frames 2400-3600 (walking), late frames, and machine CPU busy.

  slots_probe.py [--scenarios host:2,host:3,lockstep:1,lockstep:2,lockstep:3]

host: 30 Hz on the host clock (pacing: a fitting game holds 30 fps and few frames over 40 ms).
lockstep: uncapped lockstep (throughput: fps per game and in total). Writes out/slots/<n>/.
"""
import argparse, json, os, shutil, statistics, sys, time

import capture
import common

FIRST, LAST = 2400, 3600


def cpu_busy():
    f = list(map(int, open("/proc/stat").readline().split()[1:]))
    return sum(f) - f[3] - f[4], sum(f)


def scenario(mode, n, out):
    games, files = [], []
    script = open(capture.DEFAULT_SCRIPT).read().strip()
    for i in range(n):
        d = common.fresh_dir(os.path.join(out, f"{mode}{n}-{i}"))
        ft = os.path.join(d, "frametimes.txt")
        shutil.copy(capture.DEFAULT_FIGURE, os.path.join(d, "figure.dump"))
        args = ["--resolution=1280x720", "--resolution_scale=1", f"--harness_frametimes={ft}",
                f"--harness_exit={(LAST + 2) / 30}", f"--harness_script={script}",
                f"--user_data_root={common.user_data(f'slots-{mode}{n}-{i}')}",
                f"--portal_figure={os.path.join(d, 'figure.dump')}",
                f"--cache_root={os.path.join(common.ROOT, 'out/shader-cache')}"]
        if mode == "lockstep":
            args += ["--harness_lockstep", f"--frame_rate_limit={capture.LOCKSTEP_LIMIT}",
                     f"--harness_lockstep_stall_ms={capture.LOCKSTEP_STALL_MS}"]
        else:
            args += ["--frame_rate_limit=30"]
        games.append(common.Game(args, os.path.join(d, "log.txt")))
        files.append(ft)
    start, c0, samples = time.time(), cpu_busy(), []
    while any(g.alive() for g in games) and time.time() - start < 240:
        time.sleep(1)
        c1 = cpu_busy()
        samples.append(100 * (c1[0] - c0[0]) / max(1, c1[1] - c0[1]))
        c0 = c1
    for g in games:
        g.stop()
    res = {"mode": mode, "games": n, "wall_s": round(time.time() - start, 1), "per_game": []}
    for ft in files:
        try:
            t = [int(x) for x in open(ft).read().split()][FIRST - 1:LAST]
            d = sorted((b - a) / 1e6 for a, b in zip(t, t[1:]))
            res["per_game"].append({"fps": round(1000 / statistics.mean(d), 1), "p99_ms": round(d[int(len(d) * .99)], 1),
                                    "over_40ms_pct": round(100 * sum(x > 40 for x in d) / len(d), 2),
                                    "run_s": round((t[-1] - int(open(ft).readline())) / 1e9, 1)})
        except (OSError, ValueError, statistics.StatisticsError):
            res["per_game"].append({"error": "no frame times"})
    busy = sorted(samples)
    res["cpu_busy_mean_pct"] = round(statistics.mean(busy), 1) if busy else None
    res["cpu_busy_p90_pct"] = round(busy[int(len(busy) * .9)], 1) if busy else None
    return res


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--scenarios", default="host:2,host:3,lockstep:1,lockstep:2,lockstep:3")
    p.add_argument("--out", default=os.path.join(common.ROOT, "out/slots", time.strftime("%H%M")))
    a = p.parse_args()
    a.out = os.path.abspath(a.out)  # The game runs in the clone root; its file paths must be absolute.
    os.makedirs(a.out, exist_ok=True)
    results = []
    with common.lock(timing=True):
        for s in a.scenarios.split(","):
            mode, n = s.split(":")
            r = scenario(mode, int(n), a.out)
            print(json.dumps(r), flush=True)
            results.append(r)
    json.dump(results, open(os.path.join(a.out, "slots.json"), "w"), indent=1)


if __name__ == "__main__":
    sys.exit(main())
