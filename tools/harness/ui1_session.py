#!/usr/bin/env python3
"""Holds one front-end game run and relays control-socket commands from out/ui1/cmd.fifo.

Start in the background, then send lines with `ui1_send.sh '<command>'`; replies land in out/ui1/session.out.
Extra commands: `sleep <s>`, `exec <file.py>` (runs with `g` = the Game, reply = `result`), `png <name>` (shot + png into out/ui1/shots/), `end`. Quits after the run limit."""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ppm2png
from ui1_game import Game, ROOT

FIFO = os.path.join(ROOT, "out/ui1/cmd.fifo")
OUT = os.path.join(ROOT, "out/ui1/session.out")
limit = float(sys.argv[1]) if len(sys.argv) > 1 else 2400
extra = sys.argv[2:]

if not os.path.exists(FIFO):
    os.mkfifo(FIFO)
log = open(OUT, "a", buffering=1)
log.write("waiting for lock\n")
g = Game(extra=extra, exit_after=int(limit))
log.write(f"started pid {g.proc.pid}\n")
end = time.time() + limit
try:
    while time.time() < end:
        with open(FIFO) as f:
            for line in f:
                line = line.strip()
                if not line:
                    continue
                try:
                    if line == "end":
                        raise SystemExit
                    if line.startswith("sleep "):
                        time.sleep(float(line.split()[1]))
                        r = "slept"
                    elif line.startswith("exec "):
                        env = {"g": g, "ROOT": ROOT, "result": None}
                        exec(open(line.split(None, 1)[1]).read(), env)
                        r = env["result"]
                    elif line.startswith("png "):
                        p = os.path.join(ROOT, "out/ui1/shots", line.split()[1] + ".ppm")
                        r = g.cmd(f"shot {p} 640")
                        ppm2png.convert(p, p[:-4] + ".png")
                    else:
                        r = g.cmd(line)
                except SystemExit:
                    raise
                except Exception as e:  # keep the run alive on a bad command
                    r = f"error {e}"
                s = str(r)
                log.write(f"> {line}\n{s[:2000]}\n")
finally:
    g.close()
    log.write("closed\n")
