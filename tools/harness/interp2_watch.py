#!/usr/bin/env python3
"""INTERP2: write watch on guest ranges while the player walks.
interp2_watch.py <out> <frame> <hex-addr:len>[,...] [steps]"""
import json, os, shutil, sys
sys.path.insert(0, os.path.dirname(__file__))
import common

out, frame, specs = sys.argv[1], int(sys.argv[2]), sys.argv[3].split(",")
steps = int(sys.argv[4]) if len(sys.argv) > 4 else 2
common.fresh_dir(out)
sock = os.path.join(out, "ctl.sock")
shutil.copy(os.path.join(common.ROOT, "out/figure.src.dump"), os.path.join(out, "figure.dump"))
args = [f"--harness_socket={sock}", f"--user_data_root={common.user_data('interp2_watch')}",
        f"--portal_figure={os.path.join(out, 'figure.dump')}", "--harness_lockstep", "--harness_start_paused",
        "--harness_fps=60", "--frame_rate_limit=1000", "--harness_lockstep_stall_ms=20"]
with common.lock():
    g = common.Game(args, os.path.join(out, "log.txt"))
    try:
        c = common.Ctl(sock, g)
        c.run_to(frame)
        if not os.environ.get("INTERP_NOWALK"): c.cmd("input left 400"); c.cmd("step 120")
        lst = c.u32(c.u32(common.ACTOR_SETS_ROOT) + 0x1C)
        ga = c.u32(common._list_items(c, lst)[0] + 0xF4)
        node = c.u32(c.u32(ga + 0x7C) + 0x1C)
        print("game actor", hex(ga), "node", hex(node), "vt", hex(c.u32(node)), "matrix", hex(c.u32(node + 0x18)))
        for s in specs:
            a, n = s.split(":")
            b, _, off = a.partition("+")
            a = {"NODE": node, "GA": ga}.get(b, None)
            a = (a if a is not None else int(b, 16)) + int(off or "0", 16)
            c.cmd(f"watch {a:x} {n}")
        c.cmd(f"step {steps}")
        h = c.cmd("hits"); c.cmd("unwatch")
        json.dump(h, open(os.path.join(out, "hits.json"), "w"), indent=1)
        seen = {}
        for x in h["hits"]:
            k = (x["addr"], x["lr"]); seen[k] = seen.get(k, 0) + 1
        for k, v in sorted(seen.items()): print(k, v)
        print("total", h["total"])
    finally:
        g.stop()
