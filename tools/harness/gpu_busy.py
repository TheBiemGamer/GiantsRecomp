#!/usr/bin/env python3
"""Samples a GPU's busy percent every 50 ms while a command runs, then prints the mean:
gpu_busy.py <card, e.g. card1> <command...>. Only samples taken while a giantsrecompiled from this
clone runs count, so the wait for a game slot and other agents' games stay out. For machines where
perf.py's card0 is not the GPU the game runs on."""
import os
import subprocess
import sys
import threading
import time

ROOT = os.path.realpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../.."))
card, cmd = sys.argv[1], sys.argv[2:]
path = f"/sys/class/drm/{card}/device/gpu_busy_percent"
samples, done = [], threading.Event()


def our_game_runs():
    for pid in os.listdir("/proc"):
        if not pid.isdigit():
            continue
        try:
            if os.path.basename(os.readlink(f"/proc/{pid}/exe")) == "giantsrecompiled" and \
                    os.path.realpath(os.readlink(f"/proc/{pid}/cwd")).startswith(ROOT):
                return True
        except OSError:
            pass
    return False


def sample():
    running, last_check = False, 0.0
    while not done.is_set():
        now = time.monotonic()
        if now - last_check > 1.0:
            running, last_check = our_game_runs(), now
        if running:
            try:
                samples.append(int(open(path).read()))
            except (OSError, ValueError):
                pass
        time.sleep(0.05)


t = threading.Thread(target=sample)
t.start()
rc = subprocess.call(cmd)
done.set()
t.join()
print(f"gpu_busy {card}: mean {sum(samples) / max(1, len(samples)):.1f}% over {len(samples)} samples "
      "while this clone's game ran (boot and load included)")
sys.exit(rc)
