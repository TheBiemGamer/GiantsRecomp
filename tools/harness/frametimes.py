#!/usr/bin/env python3
"""Guest frame times from the harness control socket.

Polls `status` in a tight loop and records when the guest frame counter moves.
Usage: frametimes.py <socket> <start-frame> <seconds> [csv-out]
Waits until the game reaches start-frame, then measures for the given wall-clock seconds.
Sends `quit` to the game at the end. Prints frames, average frame time, 1% low (mean of the slowest 1%) and the 99th percentile.
"""
import json
import socket
import sys
import time

path, start_frame, seconds = sys.argv[1], int(sys.argv[2]), float(sys.argv[3])
csv_out = sys.argv[4] if len(sys.argv) > 4 else None

for _ in range(7200):  # the game lock may be held by another run for a long time
    try:
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.connect(path)
        break
    except OSError:
        time.sleep(1)
f = s.makefile("rw")


def frame():
    f.write("status\n")
    f.flush()
    return json.loads(f.readline())["frame"]


while frame() < start_frame:
    time.sleep(0.05)
last_frame, last_t = frame(), time.perf_counter()
end = last_t + seconds
times = []
while True:
    n, t = frame(), time.perf_counter()
    if n != last_frame:
        # A skipped count (two frames between polls) shares the gap evenly.
        times += [(t - last_t) * 1000 / (n - last_frame)] * (n - last_frame)
        last_frame, last_t = n, t
    if t >= end:
        break
times_sorted = sorted(times)
k = max(1, len(times) // 100)
print(f"frames {len(times)}  avg {sum(times) / len(times):.2f} ms  "
      f"1% low {sum(times_sorted[-k:]) / k:.2f} ms  p99 {times_sorted[-k]:.2f} ms  "
      f"max {times_sorted[-1]:.2f} ms")
if csv_out:
    with open(csv_out, "w") as o:
        o.write("\n".join(f"{x:.3f}" for x in times) + "\n")
f.write("quit\n")
f.flush()
