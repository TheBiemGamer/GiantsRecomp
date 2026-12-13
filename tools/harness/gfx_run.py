#!/usr/bin/env python3
"""One headless, muted game run under the machine-wide lock, with frame times and load sampling.

Writes <outdir>/frametimes.txt (host ns per guest frame), log.txt, samples.json (per-thread CPU
and GPU busy over time) and summary.json (frame time stats and where the time goes).

Example (resolution_scale 2, 1440p window, 40 guest seconds):
  gfx_run.py --label s2_1440 --scale 2 --out 2560x1440 --seconds 40 --script 'none:20,up:5'
"""
import argparse, fcntl, glob, json, os, shutil, signal, statistics, subprocess, sys, threading, time

CLONE = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
LOCK = os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/tmp"), "giants-recomp.lock")
CLK = os.sysconf("SC_CLK_TCK")


def gpu_busy_path():
    for p in glob.glob("/sys/class/drm/card*/device/gpu_busy_percent"):
        return p
    return None


def find_game_pid(deadline):
    exe = os.path.join(CLONE, "out/build")
    while time.time() < deadline:
        for d in glob.glob("/proc/[0-9]*"):
            try:
                if os.readlink(d + "/cwd").startswith(CLONE) and os.path.basename(os.readlink(d + "/exe")) == "giantsrecompiled":
                    return int(d.split("/")[-1])
            except OSError:
                pass
        time.sleep(0.2)
    return None


def thread_cpu(pid):
    out = {}
    for t in glob.glob(f"/proc/{pid}/task/[0-9]*"):
        try:
            st = open(t + "/stat").read()
            comm = st[st.index("(") + 1 : st.rindex(")")]
            f = st[st.rindex(")") + 2 :].split()
            out[int(t.split("/")[-1])] = (comm, (int(f[11]) + int(f[12])) / CLK)
        except (OSError, ValueError):
            pass
    return out


def sampler(pid, stop, samples, busy_file):
    while not stop.is_set():
        t = time.monotonic_ns()
        busy = None
        if busy_file:
            try:
                busy = int(open(busy_file).read())
            except (OSError, ValueError):
                pass
        try:
            psi = open("/proc/pressure/cpu").readline().split()[1]  # some avg10=X
        except OSError:
            psi = None
        samples.append({"t": t, "gpu_busy": busy, "psi_cpu": psi, "threads": thread_cpu(pid)})
        time.sleep(0.1)


def stats(frametimes_ns, skip, end):
    ts = [int(x) for x in open(frametimes_ns).read().split()]
    ts = ts[: end + 1] if end else ts
    d = [(b - a) / 1e6 for a, b in zip(ts, ts[1:])][skip:]
    if not d:
        return None
    s = sorted(d)
    n = len(s)
    worst1 = s[int(n * 0.99) :]
    return {
        "frames": n,
        "mean_ms": statistics.mean(d),
        "median_ms": s[n // 2],
        "p99_ms": s[min(n - 1, int(n * 0.99))],
        "one_pct_low_fps": 1000.0 / statistics.mean(worst1) if worst1 else 0,
        "avg_fps": 1000.0 / statistics.mean(d),
        "max_ms": s[-1],
        "t_start": ts[skip],
        "t_end": ts[-1],
    }


def load_summary(samples, t0, t1):
    win = [s for s in samples if t0 <= s["t"] <= t1]
    if len(win) < 2:
        return None
    a, b = win[0], win[-1]
    wall = (b["t"] - a["t"]) / 1e9
    threads = []
    for tid, (comm, cpu1) in b["threads"].items():
        cpu0 = a["threads"].get(tid, (comm, 0.0))[1]
        threads.append({"tid": tid, "name": comm, "cpu_pct": 100 * (cpu1 - cpu0) / wall})
    threads.sort(key=lambda x: -x["cpu_pct"])
    gb = [s["gpu_busy"] for s in win if s["gpu_busy"] is not None]
    psi = [float(s["psi_cpu"].split("=")[1]) for s in win if s.get("psi_cpu")]
    return {
        "window_s": wall,
        "other_cpu_pressure_avg10_mean": statistics.mean(psi) if psi else None,
        "loadavg_end": open("/proc/loadavg").read().split()[0],
        "gpu_busy_mean_pct": statistics.mean(gb) if gb else None,
        "gpu_busy_max_pct": max(gb) if gb else None,
        "top_threads": threads[:8],
    }


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--label", required=True)
    ap.add_argument("--scale", type=int, default=1)
    ap.add_argument("--out", default="1280x720", help="window and guest video mode, WxH")
    ap.add_argument("--effect", default="bilinear", help="present_effect: bilinear cas fsr fsr2 fsr3")
    ap.add_argument("--fxaa", default="none", help="swap_post_effect: none fxaa fxaa_extreme")
    ap.add_argument("--limit", type=int, default=1000, help="frame_rate_limit; 1000 never caps")
    ap.add_argument("--seconds", type=float, default=40, help="guest seconds (30 frames each)")
    ap.add_argument("--script", default="", help="harness_script steps")
    ap.add_argument("--shots", default="", help="guest-second:name pairs, comma separated")
    ap.add_argument("--skip-frames", type=int, default=300, help="first guest frame of the stats window")
    ap.add_argument("--end-frame", type=int, default=0, help="last guest frame of the stats window (0 = end)")
    ap.add_argument("--build", default="out/build/ffx")
    ap.add_argument("--draw-log", action="store_true")
    ap.add_argument("--figure", default=os.path.join(CLONE, "out/gfx1/fig/spyro.src.dump"),
                    help="figure dump for the virtual portal (copied per run, the game writes to it)")
    ap.add_argument("--extra", default="", help="more game options, quoted")
    ap.add_argument("--outroot", default=os.path.join(CLONE, "out/gfx1"))
    ap.add_argument("--timeout", type=int, default=900)
    a = ap.parse_args()

    odir = os.path.join(a.outroot, a.label)
    os.makedirs(odir, exist_ok=True)
    w, h = a.out.split("x")
    shots = ",".join(f"{s.split(':')[0]}:{odir}/{s.split(':')[1]}.ppm" for s in a.shots.split(",") if s)
    # "--name value" is not parsed for cvars that register late (GPU plugin, presenter): use "--name=value".
    opts = {
        "game_data_root": os.path.join(CLONE, "rom"), "resolution": a.out,
        "resolution_scale": a.scale, "present_effect": a.effect, "swap_post_effect": a.fxaa,
        "frame_rate_limit": a.limit, "harness_exit": a.seconds,
        "harness_frametimes": f"{odir}/frametimes.txt",
    }
    if a.figure:
        shutil.copyfile(a.figure, odir + "/figure.dump")
        opts["portal_figure"] = odir + "/figure.dump"
    if a.script:
        opts["harness_script"] = a.script
    if shots:
        opts["harness_shots"] = shots
    if a.draw_log:
        opts["draw_log"] = f"{odir}/draw_log.txt"
    game = [os.path.join(CLONE, a.build, "giantsrecompiled"), "--audio_mute"]
    game += [f"--{k}={v}" for k, v in opts.items()] + a.extra.split()
    cmd = ["gamescope", "--backend", "headless", "-W", w, "-H", h, "--"] + game
    env = dict(os.environ, SDL_VIDEODRIVER="x11",
               LD_LIBRARY_PATH=os.path.join(CLONE, "thirdparty/rexglue-sdk/out/linux-amd64"))

    lock = open(LOCK, "a")
    t_wait = time.time()
    fcntl.flock(lock, fcntl.LOCK_EX)
    print(f"[{a.label}] lock acquired after {time.time() - t_wait:.0f}s", flush=True)
    with open(odir + "/log.txt", "w") as log:
        proc = subprocess.Popen(cmd, cwd=CLONE, env=env, stdout=log, stderr=subprocess.STDOUT,
                                start_new_session=True)
        samples, stop = [], threading.Event()
        pid = find_game_pid(time.time() + 60)
        if pid:
            th = threading.Thread(target=sampler, args=(pid, stop, samples, gpu_busy_path()), daemon=True)
            th.start()
        try:
            proc.wait(timeout=a.timeout)
        except subprocess.TimeoutExpired:
            os.killpg(proc.pid, signal.SIGTERM)
            time.sleep(3)
            if proc.poll() is None:
                os.killpg(proc.pid, signal.SIGKILL)
        stop.set()
        # The game exits via _Exit; make sure nothing of ours stays behind before the lock goes.
        if proc.poll() is None:
            proc.wait()
        try:
            os.killpg(proc.pid, signal.SIGTERM)
        except ProcessLookupError:
            pass
    fcntl.flock(lock, fcntl.LOCK_UN)

    summary = {"label": a.label, "args": vars(a)}
    ft = odir + "/frametimes.txt"
    if os.path.exists(ft):
        st = stats(ft, a.skip_frames, a.end_frame)
        summary["frames"] = st
        if st:
            summary["load"] = load_summary(samples, st["t_start"], st["t_end"])
    json.dump(samples, open(odir + "/samples.json", "w"))
    json.dump(summary, open(odir + "/summary.json", "w"), indent=1)
    print(json.dumps({k: summary.get(k) for k in ("label", "frames", "load")}, indent=1))


if __name__ == "__main__":
    main()
