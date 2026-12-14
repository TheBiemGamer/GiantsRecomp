#!/usr/bin/env python3
"""Boot and loading timer: runs the game once and logs frames, file reads and CPU over wall time.

Writes <out>/timeline.csv (one row per 5 ms poll), <out>/events.csv (inputs and shots),
<out>/log.txt (game log) and small PPM shots. Holds the machine-wide game lock for the run.
"""
import argparse
import json
import os
import shutil
import signal
import socket
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
BIN = os.path.join(ROOT, "out/build/rel/giantsrecompiled")


def parse_args():
    p = argparse.ArgumentParser()
    p.add_argument("--out", required=True, help="Run folder, emptied first.")
    p.add_argument("--front-end", action="store_true",
                   help="Boot the title screen (out/fe/rom) instead of Level 213.")
    p.add_argument("--cache", default=None,
                   help="Shader cache folder; kept between runs. 'cold' with --cold-cache empties it.")
    p.add_argument("--cold-cache", action="store_true", help="Empty the shader cache folder first.")
    p.add_argument("--seconds", type=float, default=90, help="Wall seconds to run.")
    p.add_argument("--press", default="",
                   help="Inputs as start_s:button:frames[:every_s[:until_s]], comma separated; "
                        "every_s repeats the press until until_s.")
    p.add_argument("--shot-every", type=float, default=0, help="Wall seconds between 320 px shots.")
    p.add_argument("--figure", default=os.path.join(ROOT, "out/load1/figure.src.dump"))
    p.add_argument("--extra", default="", help="Extra game flags, space separated.")
    p.add_argument("--bin", default=BIN,
                   help="Game binary; its folder is the run's working folder and is searched for libraries first.")
    p.add_argument("--functional", action="store_true",
                   help="Take a shared game slot instead of running alone (no wall-clock numbers).")
    return p.parse_args()


class Ctl:
    def __init__(self, path):
        self.path = path
        self.s = None

    def cmd(self, line):
        try:
            if self.s is None:
                self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                self.s.settimeout(2)
                self.s.connect(self.path)
                self.f = self.s.makefile("rb")
            self.s.sendall((line + "\n").encode())
            return json.loads(self.f.readline())
        except (OSError, ValueError):
            self.s = None
            return None


def game_pid(session):
    # The binary path is unique to this clone; the session tells this run's game from another
    # run of the same clone.
    for d in os.listdir("/proc"):
        if d.isdigit():
            try:
                if os.readlink(f"/proc/{d}/exe") == BIN and os.getsid(int(d)) == session:
                    return int(d)
            except OSError:
                pass
    return None


def proc_io(pid):
    d = {}
    try:
        for line in open(f"/proc/{pid}/io"):
            k, v = line.split(":")
            d[k] = int(v)
    except OSError:
        pass
    return d


def thread_cpu(pid):
    """Returns {thread name: cpu ticks} summed over threads with that name."""
    out = {}
    try:
        for tid in os.listdir(f"/proc/{pid}/task"):
            try:
                st = open(f"/proc/{pid}/task/{tid}/stat").read()
            except OSError:
                continue
            name = st[st.index("(") + 1:st.rindex(")")]
            f = st[st.rindex(")") + 2:].split()
            out[name] = out.get(name, 0) + int(f[11]) + int(f[12])
    except OSError:
        pass
    return out


def main():
    global BIN
    a = parse_args()
    BIN = os.path.abspath(a.bin)
    out = os.path.abspath(a.out)
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(os.path.join(out, "shots"))
    user = os.path.join(out, "user")
    os.makedirs(user)
    cache = os.path.abspath(a.cache) if a.cache else os.path.join(out, "cache")
    if a.cold_cache:
        shutil.rmtree(cache, ignore_errors=True)
    os.makedirs(cache, exist_ok=True)
    figure = os.path.join(out, "figure.dump")
    shutil.copy(a.figure, figure)
    sock = f"/tmp/load1-{os.getpid()}.sock"
    data = os.path.join(ROOT, "out/fe/rom" if a.front_end else "rom")

    presses = []
    for item in filter(None, a.press.split(",")):
        f = item.split(":")
        start, button, frames = float(f[0]), f[1], int(f[2])
        every = float(f[3]) if len(f) > 3 else 0
        until = float(f[4]) if len(f) > 4 else a.seconds
        t = start
        while True:
            presses.append((t, button, frames))
            if not every or t + every > until:
                break
            t += every
    presses.sort()

    game = [BIN, "--audio_mute", "--physical_input=false", "--portal_mode=software", f"--game_data_root={data}", f"--user_data_root={user}",
            f"--cache_root={cache}", f"--portal_figure={figure}", f"--harness_socket={sock}",
            f"--log_file={os.path.join(out, 'log.txt')}"] + a.extra.split()
    cmd = ["gamescope", "--backend", "headless", "-W", "1280", "-H", "720", "--"] + game
    # The driver's own pipeline cache lives with ours, so a cold run is cold for both.
    env = dict(os.environ, SDL_VIDEODRIVER="x11", MESA_SHADER_CACHE_DIR=os.path.join(cache, "mesa"),
               LD_LIBRARY_PATH=os.path.dirname(BIN) + ":" + os.path.join(ROOT, "thirdparty/rexglue-sdk/out/linux-amd64"))

    slot = common.lock(timing=not a.functional)
    slot.__enter__()
    tl = open(os.path.join(out, "timeline.csv"), "w")
    ev = open(os.path.join(out, "events.csv"), "w")
    tl.write("t,frame,gpu_frame,syscr,rchar,read_bytes,cpu_main,cpu_total,top_thread,top_ticks\n")
    ev.write("t,kind,detail\n")
    t0 = time.monotonic()
    proc = subprocess.Popen(cmd, cwd=os.path.dirname(BIN), env=env,
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                            start_new_session=True)
    ctl = Ctl(sock)
    pid = None
    next_shot = 0.0
    last_cpu = {}
    try:
        while True:
            t = time.monotonic() - t0
            if t > a.seconds or proc.poll() is not None:
                break
            if pid is None:
                pid = game_pid(proc.pid)
                if pid:
                    cwd = os.readlink(f"/proc/{pid}/cwd")
                    assert cwd.startswith(ROOT), cwd
            st = ctl.cmd("status") if pid else None
            frame = st["frame"] if st else -1
            gpu = st["gpu_frame"] if st else -1
            io = proc_io(pid) if pid else {}
            cpu = thread_cpu(pid) if pid and int(t * 200) % 20 == 0 else None
            top, top_ticks, main_ticks, total = "", 0, 0, 0
            if cpu is not None:
                total = sum(cpu.values())
                main_ticks = cpu.get("giantsrecompile", 0)
                delta = {k: v - last_cpu.get(k, 0) for k, v in cpu.items()}
                if delta:
                    top = max(delta, key=delta.get)
                    top_ticks = delta[top]
                last_cpu = cpu
            tl.write(f"{t:.4f},{frame},{gpu},{io.get('syscr', '')},{io.get('rchar', '')},"
                     f"{io.get('read_bytes', '')},{main_ticks if cpu is not None else ''},"
                     f"{total if cpu is not None else ''},{top},{top_ticks if cpu is not None else ''}\n")
            while st and presses and presses[0][0] <= t:
                _, button, frames = presses.pop(0)
                ctl.cmd(f"input {button} {frames}")
                ev.write(f"{t:.4f},input,{button}\n")
            if int(t * 200) % 200 == 0:
                # Builds by other agents are not under the game lock; the load average flags contended runs.
                ev.write(f"{t:.4f},loadavg,{open('/proc/loadavg').read().split()[0]}\n")
            if st and a.shot_every and t >= next_shot:
                path = os.path.join(out, "shots", f"{t:07.2f}.ppm")
                r = ctl.cmd(f"shot {path} 320")
                ev.write(f"{t:.4f},shot,{path if r and r.get('ok') else 'fail'}\n")
                next_shot = t + a.shot_every
            time.sleep(0.005)
    finally:
        cpu = thread_cpu(pid) if pid else {}
        with open(os.path.join(out, "threads.json"), "w") as f:
            json.dump(cpu, f, indent=1)
        if proc.poll() is None:
            if pid and os.readlink(f"/proc/{pid}/cwd").startswith(ROOT):
                os.kill(pid, signal.SIGTERM)
            try:
                proc.wait(10)
            except subprocess.TimeoutExpired:
                if pid:
                    os.kill(pid, signal.SIGKILL)
                os.killpg(proc.pid, signal.SIGKILL)
                proc.wait()
        tl.close()
        ev.close()
        try:
            os.unlink(sock)
        except OSError:
            pass
    print(out)


if __name__ == "__main__":
    sys.exit(main())
