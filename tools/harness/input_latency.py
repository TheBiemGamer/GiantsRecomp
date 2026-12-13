#!/usr/bin/env python3
"""Measures guest frames from an injected pad input to the first changed frame.

Usage: input_latency.py <socket> <out-dir> <wait-frame> [button ...]
Start the game with --harness_socket <socket> first (input_latency.sh does both).
Waits for guest frame <wait-frame>, then for each button (default: cright a):
pauses, steps 4 frames without input to measure frame-to-frame noise, sets the input,
then steps one frame at a time for 10 frames, saving each frame. Prints the mean
absolute difference between consecutive frames; the first frame well above the noise
is the response. Frame N is the Nth VdSwap; its shot waits until the GPU presented it.
"""
import json
import socket
import sys
import time

import numpy as np

path, out, wait_frame = sys.argv[1], sys.argv[2], int(sys.argv[3])
buttons = sys.argv[4:] or ["cright", "a"]
for _ in range(7200):  # the game lock may be held by another run for a long time
    try:
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.connect(path)
        break
    except OSError:
        time.sleep(1)
f = s.makefile("rw")


def cmd(line):
    f.write(line + "\n")
    f.flush()
    reply = json.loads(f.readline())
    assert reply["ok"], (line, reply)
    return reply


def ppm(p):
    data = open(p, "rb").read()
    parts = data.split(maxsplit=4)
    w, h = int(parts[1]), int(parts[2])
    return np.frombuffer(parts[4][: w * h * 3], np.uint8).reshape(h, w, 3).astype(np.int16)


def step_shot(name):
    r = cmd("step 1")
    p = f"{out}/{name}.ppm"
    cmd(f"shot {p}")
    return r["frame"], ppm(p)


while cmd("status")["frame"] < wait_frame:
    time.sleep(1)
results = {}
for b in buttons:
    cmd("pause")
    frame, prev = step_shot(f"{b}_base0")
    noise = []
    for i in range(1, 4):
        _, img = step_shot(f"{b}_base{i}")
        noise.append(float(np.abs(img - prev).mean()))
        prev = img
    set_at = cmd("status")["frame"]
    cmd(f"input {b} 12")
    series = []
    for i in range(1, 11):
        fr, img = step_shot(f"{b}_{i:02d}")
        series.append(round(float(np.abs(img - prev).mean()), 3))
        prev = img
    floor = max(noise) * 2 + 0.05
    first = next((i + 1 for i, d in enumerate(series) if d > floor), None)
    results[b] = {"set_at_frame": set_at, "noise": [round(n, 3) for n in noise],
                  "diffs": series, "first_changed_frame_after_input": first}
    print(b, json.dumps(results[b]), flush=True)
    cmd("resume")
    time.sleep(3)
json.dump(results, open(f"{out}/latency.json", "w"), indent=1)
f.write("quit\n")
f.flush()
