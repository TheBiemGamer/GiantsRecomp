#!/usr/bin/env python3
"""INTERP2: per presented frame, the player's drawn world position, the drawn view and a shot, per mode.
interp2_shots.py <out> <start_frame> <modes,comma> [nframes] [input] [fps]
Modes: 0 = logic_30hz_interp off, 1 = on without blending (reference), 3 = on. fps defaults to 60.
INTERP_NEAR=<name|x,y,z>[;...] first teleports the player next to each actor's placed position (or to the
point) in turn, waiting 2 s after each. INTERP_WAIT=<frames at 60 Hz> waits before the walk;
INTERP_LEAD=<frames at 60 Hz> (default 120) is the walk before the burst.
INTERP_TELE=<i>:<dx> moves the player dx metres along x (actor info +0x3C) before burst frame i.
INTERP_FIG=<dump> uses that figure instead of out/figure.src.dump.
Reads the INTERP_NODE and INTERP_ACTORS log lines (--logic_interp_log)."""
import glob, json, os, shutil, struct, sys
sys.path.insert(0, os.path.dirname(__file__))
import common

out, start, modes = sys.argv[1], int(sys.argv[2]), sys.argv[3].split(",")
n = int(sys.argv[4]) if len(sys.argv) > 4 else 32
inp = sys.argv[5] if len(sys.argv) > 5 else "left"
fps = int(sys.argv[6]) if len(sys.argv) > 6 else 60
os.makedirs(out, exist_ok=True)
for mode in modes:
    d = os.path.join(out, f"m{mode}"); common.fresh_dir(d)
    sock = os.path.join(d, "ctl.sock")
    shutil.copy(os.environ.get("INTERP_FIG", os.path.join(common.ROOT, "out/figure.src.dump")), os.path.join(d, "figure.dump"))
    args = [f"--harness_socket={sock}", f"--user_data_root={common.user_data(f'interp2_m{mode}')}",
            f"--portal_figure={os.path.join(d, 'figure.dump')}", "--harness_lockstep", "--harness_start_paused",
            f"--harness_fps={fps}", "--frame_rate_limit=1000", "--harness_lockstep_stall_ms=20",
            f"--logic_30hz_interp={'false' if mode == '0' else 'true'}", f"--logic_interp_blend={'true' if mode == '3' else 'false'}",
            "--logic_interp_log=true"] + os.environ.get("INTERP_EXTRA", "").split()
    with common.lock():
        g = common.Game(args, os.path.join(d, "log.txt"))
        try:
            c = common.Ctl(sock, g)
            c.run_to(start * fps // 60)
            near = os.environ.get("INTERP_NEAR")
            for target in (near.split(";") if near else []):
                table = c.u32(common.ACTOR_SETS_ROOT) + 0x1C
                if "," in target:  # x,y,z; actor names can start with a digit
                    q = [float(x) for x in target.split(",")]
                else:
                    found = [a for i in range(4) for a in common._list_items(c, c.u32(table + 4 * i))
                             if common._cstr(c, c.u32(a + common.ACTOR_NAME)) == target]
                    q = struct.unpack(">3f", c.peek(found[0] + 0x24, 12))  # placed position
                    q = (q[0] + 1, q[1] + 0.5, q[2])
                info = common._list_items(c, c.u32(table))[0]
                c.cmd(f"poke {info + common.ACTOR_POS:x} {struct.pack('>3f', *q).hex()}")
                c.cmd(f"step {120 * fps // 60}")
            c.cmd(f"step {int(os.environ.get('INTERP_WAIT', '0')) * fps // 60}") if os.environ.get("INTERP_WAIT") else None
            c.cmd(f"input {inp} {n + 2000}")
            c.cmd(f"step {int(os.environ.get('INTERP_LEAD', '120')) * fps // 60}")
            tele = os.environ.get("INTERP_TELE")
            for i in range(n):
                if tele and i == int(tele.split(":")[0]):
                    lst = c.u32(c.u32(common.ACTOR_SETS_ROOT) + 0x1C)
                    info = common._list_items(c, lst)[0]
                    p = struct.unpack(">3f", c.peek(info + common.ACTOR_POS, 12))
                    c.cmd(f"poke {info + common.ACTOR_POS:x} {struct.pack('>3f', p[0] + float(tele.split(':')[1]), p[1], p[2]).hex()}")
                c.cmd("step 1")
                if i < 24: c.cmd(f"shot {os.path.join(d, f's{i:02d}.ppm')}")
        finally:
            g.stop()
            shutil.copy(max(glob.glob(os.path.join(common.ROOT, "out/build/rel/logs/*.log")), key=os.path.getmtime), os.path.join(d, "game.log"))
    log = open(os.path.join(d, "game.log"), errors="replace").read().splitlines()
    lines = [l for l in log if "INTERP_NODE " in l][-n:]
    actors = [l for l in log if "INTERP_ACTORS" in l][-n:]
    rows = []
    for l, al in zip(lines, actors):
        kv = dict(p.split("=", 1) for p in l.split("INTERP_NODE", 1)[1].split() if "=" in p)
        rows.append({"f": int(kv["f"]), "tick": int(kv["tick"]), "t": float(kv["t"]), "node": kv["node"],
                     "pos": [float(x) for x in kv["pos"].split(",")],
                     "view": [float(x) for x in kv["view"].strip(",").split(",")],
                     "proj": [float(x) for x in kv["proj"].strip(",").split(",")],
                     "actors": {k: [float(x) for x in v.split(",")[:3]] for k, v in
                                (p.split("=", 1) for p in al.split("INTERP_ACTORS", 1)[1].split()[1:] if "=" in p)}})
    json.dump(rows, open(os.path.join(d, "rows.json"), "w"))
    print("mode", mode, "rows", len(rows))
