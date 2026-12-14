#!/usr/bin/env python3
"""Checks the harness control socket: pause, step, shot, peek, poke, resume, quit.

Usage: socket_check.py <socket> <out-dir>
Start the game with --harness_socket first (socket_check.sh does both).
Waits for guest frame 2250 (level 213 gameplay), then runs each command and checks its answer.
The poke writes a changed word while paused, reads it back and restores it.
"""
import json
import socket
import sys
import time

path, out = sys.argv[1], sys.argv[2]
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
    print(f"{line} -> {json.dumps(reply)[:120]}")
    assert reply["ok"], reply
    return reply


while cmd("status")["frame"] < 2250:
    time.sleep(2)
p = cmd("pause")
assert p["paused"] and p["blocked"]
frame = p["frame"]
assert cmd("step 10")["frame"] == frame + 10
cmd(f"shot {out}/socket_shot.ppm")
addr = "82673738"
old = cmd(f"peek {addr} 4")["hex"]
new = f"{int(old, 16) ^ 0x1:08x}"
cmd(f"poke {addr} {new}")
assert cmd(f"peek {addr} 4")["hex"] == new
cmd(f"poke {addr} {old}")
assert cmd(f"peek {addr} 4")["hex"] == old
assert not cmd("resume")["paused"]
time.sleep(2)
assert cmd("status")["frame"] > frame + 10
f.write("quit\n")
f.flush()
print("socket check passed")
