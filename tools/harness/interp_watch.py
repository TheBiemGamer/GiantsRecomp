#!/usr/bin/env python3
"""INTERP1 probe: who writes the render traversal's camera block, and its matrices per frame."""
import json, os, struct, sys
sys.path.insert(0, os.path.dirname(__file__))
import common

REGISTRY, VPS_META = 0x826F429C, 0x82671378
out = sys.argv[1]; frame = int(sys.argv[2]) if len(sys.argv) > 2 else 6000
extra = sys.argv[3].split() if len(sys.argv) > 3 else []
common.fresh_dir(out)
sock = os.path.join(out, "ctl.sock")
user = common.user_data("interp_watch")
import shutil; shutil.copy(os.path.join(common.ROOT, "out/figure.src.dump"), os.path.join(out, "figure.dump"))
args = [f"--harness_socket={sock}", f"--user_data_root={user}", f"--portal_figure={os.path.join(out, 'figure.dump')}",
        "--harness_lockstep", "--harness_start_paused", "--frame_rate_limit=1000", "--harness_lockstep_stall_ms=20"] + extra
with common.lock():
    g = common.Game(args, os.path.join(out, "log.txt"))
    try:
        c = common.Ctl(sock, g)
        c.run_to(frame)
        u = c.u32
        lst = u(u(REGISTRY) + 0x34)
        vps = u(u(lst + 0x14) + 4 * u(u(VPS_META) + 0x48))
        t = u(u(u(u(u(vps + 8) + 0x14)) + 0x1C) + 0x30)
        print("traversal", hex(t))
        res = {"traversal": t, "frames": []}
        for i in range(3):
            blk = c.peek(t, 0x300)
            res["frames"].append(blk.hex())
            c.cmd("step 1")
        c.cmd(f"watch {t + 0x80:x} 0x260")
        c.cmd("step 1")
        hits = c.cmd("hits")
        c.cmd("unwatch")
        res["hits"] = hits
        # Second watch: the camera-world rows only, over 2 frames, to see all writers.
        c.cmd(f"watch {t + 0xA0:x} 0x80")
        c.cmd("step 2")
        res["hits2"] = c.cmd("hits")
        c.cmd("unwatch")
        json.dump(res, open(os.path.join(out, "watch.json"), "w"), indent=1)
    finally:
        g.stop()
