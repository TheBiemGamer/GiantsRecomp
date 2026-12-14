#!/usr/bin/env python3
"""Standard performance capture: Level 213 gameplay with Spyro walking, frame times over a fixed
window of guest frames, CPU per thread and GPU busy. Runs alone (a timing slot), on the host clock
as a player does (lockstep caps the frame rate).

Writes <out>/run<N>/ (frametimes.txt, log.txt) and <out>/perf.json, and prints one table.

  perf.py --label s2 --scale 2 --runs 2
  perf.py --table out/perf/s1/perf.json out/perf/s2/perf.json
"""
import argparse
import json
import os
import shutil
import signal
import statistics
import sys
import threading
import time

import capture
import common

CLK = os.sysconf("SC_CLK_TCK")
# Thread names in /proc: the guest's main thread and the thread that feeds the GPU.
THREADS = {"guest": "Main XThread", "gpu_cmd": "GPU Commands"}


def gpu_busy_file(pid=None, opened_only=False):
    """gpu_busy_percent of the GPU the game renders on: the DRM device it has open. Before that
    is known, the card with the most VRAM, so a machine with an iGPU does not report the iGPU."""
    cards = {}
    for d in os.listdir("/sys/class/drm"):
        p = f"/sys/class/drm/{d}/device/gpu_busy_percent"
        if os.path.exists(p):
            cards[d] = p
    if pid:
        for fd in os.listdir(f"/proc/{pid}/fd"):
            try:
                dev = os.path.basename(os.readlink(f"/proc/{pid}/fd/{fd}"))
            except OSError:
                continue
            if dev in cards:
                return cards[dev]
    if opened_only:
        return None

    def vram(d):
        try:
            return int(open(f"/sys/class/drm/{d}/device/mem_info_vram_total").read())
        except (OSError, ValueError):
            return 0
    return cards[max(cards, key=vram)] if cards else None


def thread_cpu(pid):
    """{name: cpu seconds} over the game's threads; threads with one name are summed."""
    out = {}
    for t in os.listdir(f"/proc/{pid}/task"):
        try:
            st = open(f"/proc/{pid}/task/{t}/stat").read()
        except OSError:
            continue
        name = st[st.index("(") + 1:st.rindex(")")].split(" (")[0].strip()
        f = st[st.rindex(")") + 2:].split()
        out[name] = out.get(name, 0) + (int(f[11]) + int(f[12])) / CLK
    return out


def sample(game, stop, samples, busy):
    pid, found = None, False
    while not stop.is_set():
        pid = pid or game.game_pid()
        if pid:
            if not found:  # The game opens its render device during boot.
                opened = gpu_busy_file(pid, opened_only=True)
                busy, found = opened or busy, bool(opened)
            try:
                gpu = int(open(busy).read()) if busy else None
                samples.append((time.monotonic_ns(), gpu, thread_cpu(pid)))
            except (OSError, ValueError):
                pass
        time.sleep(0.1)


def stats(times, first, last, samples):
    """Frame times of guest frames first..last (times[i] is the host time of frame i + 1)."""
    t = times[first - 2:last]
    d = sorted((b - a) / 1e6 for a, b in zip(t, t[1:]))
    if len(d) < 100:
        return None
    pct = lambda p: d[min(len(d) - 1, int(len(d) * p))]
    r = {"frames": len(d), "avg_ms": statistics.mean(d), "p1_ms": pct(0.01), "p50_ms": pct(0.5),
         "p99_ms": pct(0.99), "low1_ms": statistics.mean(d[-max(1, len(d) // 100):]), "max_ms": d[-1], "avg_fps": 1000 / statistics.mean(d)}
    # The steady clock of the game and time.monotonic_ns() are both CLOCK_MONOTONIC.
    win = [s for s in samples if t[0] <= s[0] <= t[-1]]
    if len(win) >= 2:
        wall = (win[-1][0] - win[0][0]) / 1e9
        cpu = {k: 100 * (win[-1][2].get(n, 0) - win[0][2].get(n, 0)) / wall for k, n in THREADS.items()}
        gpu = [s[1] for s in win if s[1] is not None]
        r["gpu_busy_pct"] = statistics.mean(gpu) if gpu else None
        r.update({f"{k}_cpu_pct": v for k, v in cpu.items()})
        # Uncapped, the guest thread also spins while it waits for the GPU, so GPU busy goes first.
        if r["gpu_busy_pct"] is not None and r["gpu_busy_pct"] >= 90:
            r["bound"] = "GPU"
        elif max(cpu.values()) >= 90:
            r["bound"] = "CPU " + max(cpu, key=cpu.get)
        else:
            r["bound"] = "unclear"
    return r


def run(a, out, script):
    os.makedirs(out, exist_ok=True)
    ft = os.path.join(out, "frametimes.txt")
    user = common.user_data("perf-" + os.path.basename(os.path.dirname(out)) + "-" + os.path.basename(out))
    shutil.copy(a.figure, os.path.join(out, "figure.dump"))
    args = [f"--resolution={a.resolution}", f"--resolution_scale={a.scale}",
            f"--frame_rate_limit={a.limit}", f"--harness_frametimes={ft}",
            f"--harness_exit={(a.last + 2) / 30}", f"--user_data_root={user}",
            f"--portal_figure={os.path.join(out, 'figure.dump')}",
            f"--cache_root={os.path.join(common.ROOT, 'out/shader-cache')}"]
    args += [f"--harness_script={script}"] if script else []
    args += a.extra.split()
    samples, stop = [], threading.Event()
    w, h = map(int, a.resolution.split("x"))
    with common.lock(timing=True):
        game = common.Game(args, os.path.join(out, "log.txt"), a.bin, size=(w, h))
        th = threading.Thread(target=sample, args=(game, stop, samples, gpu_busy_file()), daemon=True)
        th.start()
        try:
            deadline = time.time() + a.timeout
            while game.alive() and time.time() < deadline:
                time.sleep(0.5)
        finally:
            stop.set()
            game.stop()
    if not os.path.exists(ft):
        return {"error": f"no frame times (crash or timeout); see {out}/log.txt"}
    times = [int(x) for x in open(ft).read().split()]
    return stats(times, a.first, a.last, samples) or {"error": f"only {len(times)} frames"}


def table(results):
    cols = ["avg_ms", "p1_ms", "p50_ms", "p99_ms", "low1_ms", "max_ms", "avg_fps", "gpu_busy_pct", "guest_cpu_pct", "gpu_cmd_cpu_pct"]
    print(f"{'run':24} " + " ".join(f"{c.replace('_pct', '%').replace('_ms', ''):>9}" for c in cols) + "  bound")
    for name, r in results:
        if "error" in r:
            print(f"{name:24} {r['error']}")
            continue
        print(f"{name:24} " + " ".join(f"{r.get(c) or 0:9.2f}" for c in cols) + f"  {r.get('bound', '')}")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--label", default="default", help="Results go in out/perf/<label>/.")
    p.add_argument("--bin", default=common.BIN, help="Game binary (default: this clone's release build).")
    p.add_argument("--scale", type=int, default=1, help="resolution_scale.")
    p.add_argument("--resolution", default="1280x720", help="Window and output size, WxH.")
    p.add_argument("--limit", type=int, default=1000, help="frame_rate_limit; 1000 never caps.")
    p.add_argument("--frames", default="8500:9800",
                   help="first:last guest frame (from boot) of the measured window. The default is "
                        "Spyro walking in the courtyard with the HUD up, uncapped (the GFX1 window).")
    p.add_argument("--script", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "gfx1_walk.txt"),
                   help="Input script file; empty for none.")
    p.add_argument("--figure", default=capture.DEFAULT_FIGURE, help="Figure dump for the portal.")
    p.add_argument("--runs", type=int, default=1, help="Runs in a row; the table shows the spread.")
    p.add_argument("--extra", default="", help="More game options, space separated, as --name=value.")
    p.add_argument("--timeout", type=int, default=480, help="Seconds before a run counts as hung.")
    p.add_argument("--table", nargs="+", metavar="JSON", help="Print the table of saved perf.json files only.")
    a = p.parse_args()
    if a.table:
        table([(f"{json.load(open(f))['label']}/{k}", r) for f in a.table for k, r in json.load(open(f))["runs"].items()])
        return 0
    a.first, a.last = map(int, a.frames.split(":"))
    out = os.path.join(common.ROOT, "out/perf", a.label)
    script = open(a.script).read().strip() if a.script else ""
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))
    runs = {}
    for i in range(a.runs):
        runs[f"run{i + 1}"] = run(a, os.path.join(out, f"run{i + 1}"), script)
        print(json.dumps({f"run{i + 1}": runs[f"run{i + 1}"]}), flush=True)
    ok = [r for r in runs.values() if "error" not in r]
    result = {"label": a.label, "binary": os.path.realpath(a.bin), "args": vars(a), "runs": runs}
    if len(ok) > 1:
        avg = [r["avg_ms"] for r in ok]
        result["spread_pct"] = round(100 * (max(avg) - min(avg)) / min(avg), 2)
    json.dump(result, open(os.path.join(out, "perf.json"), "w"), indent=1)
    table([(f"{a.label}/{k}", r) for k, r in runs.items()])
    if "spread_pct" in result:
        print(f"avg frame time spread over {len(ok)} runs: {result['spread_pct']}%")
    return 0 if len(ok) == a.runs else 1


if __name__ == "__main__":
    sys.exit(main())
