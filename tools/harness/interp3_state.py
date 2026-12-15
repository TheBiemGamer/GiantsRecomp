#!/usr/bin/env python3
"""INTERP3: game state after the same input with and without the zero-step physics pass.
interp3_state.py <out> <variant>[,...] [start_frame]
Variants (a suffix such as _2 repeats one): m1 = logic every other frame, no blend (GIANTS_INTERP=1); m3off = logic_30hz_interp as shipped
(pose flags, logic_interp_pose_pass=false); m3on = logic_30hz_interp with the zero-step physics pass. All boot in
mode 1 at 60 FPS lockstep and switch at start_frame (default 6000), so loading is the same. Then the RNG
is fixed and a fixed input plays; at each checkpoint frame the tool dumps guest memory (cp<N>_*.bin) and
the actor list (cp<N>.json). INTERP3_NODUMP=1 skips the memory dumps. Compare runs with interp3_diff.py."""
import glob, json, os, shutil, struct, sys
sys.path.insert(0, os.path.dirname(__file__))
import common

REGIONS = [(0x40000000, 0x40000000), (0x82000000, 0x00800000), (0xA0000000, 0x40000000)]
# (frames to hold, pad spec); frames at 60 FPS, the same in every variant.
SCRIPT = [(240, "left"), (6, "x"), (30, None), (6, "x"), (30, None), (180, "up"), (6, "a"), (60, None),
          (240, "down"), (6, "x"), (60, "right"), (240, "right+x"), (120, None), (180, "left")]
CHECKPOINTS = [600, 1400]


def actors(c):
    table = c.u32(common.ACTOR_SETS_ROOT) + 0x1C
    out = []
    for s in range(4):
        for a in common._list_items(c, c.u32(table + 4 * s)):
            ga = c.u32(a + 0xF4)
            out.append({"set": s, "info": a, "name": common._cstr(c, c.u32(a + common.ACTOR_NAME)), "ga": ga,
                        "pos": struct.unpack(">3f", c.peek(a + common.ACTOR_POS, 12)),
                        "info_hex": c.peek(a, 0x200).hex(), "ga_hex": c.peek(ga, 0x400).hex() if ga else ""})
    return out


out, variants = sys.argv[1], sys.argv[2].split(",")
start = int(sys.argv[3]) if len(sys.argv) > 3 else 6000
os.makedirs(out, exist_ok=True)
for v in variants:
    d = os.path.join(out, v); common.fresh_dir(d)
    sock = os.path.join(d, "ctl.sock")
    shutil.copy(os.path.join(common.ROOT, "out/figure.src.dump"), os.path.join(d, "figure.dump"))
    args = [f"--harness_socket={sock}", f"--user_data_root={common.user_data(f'interp3_{v}')}",
            f"--portal_figure={os.path.join(d, 'figure.dump')}", "--harness_lockstep", "--harness_start_paused",
            "--harness_fps=60", "--frame_rate_limit=1000", "--harness_lockstep_stall_ms=20"]
    os.environ["GIANTS_INTERP"] = "1"
    os.environ.pop("GIANTS_INTERP_WATCH", None)
    with common.lock():
        g = common.Game(args, os.path.join(d, "log.txt"))
        try:
            c = common.Ctl(sock, g)
            c.run_to(start)
            assert common.set_rng(c), "no RNG yet"
            kind = v.split("_")[0]  # m1_2 repeats m1, for the noise floor
            if kind != "m1":
                c.cmd(f"set logic_interp_pose_pass {'true' if kind == 'm3on' else 'false'}")
                c.cmd("set logic_30hz_interp true")
            frame, track = 0, []
            todo = sorted(CHECKPOINTS)
            for hold, pad in SCRIPT:
                if pad: c.cmd(f"input {pad} {hold}")
                for _ in range(hold // 10 or 1):
                    n = min(10, hold) if hold >= 10 else hold
                    c.cmd(f"step {n}"); frame += n
                    track.append([frame, common.player_position(c)])
                    if todo and frame >= todo[0]:
                        cp = todo.pop(0)
                        for base, size in ([] if os.environ.get("INTERP3_NODUMP") else REGIONS):
                            c.cmd(f"dump {base:x} {size:x} {os.path.join(d, f'cp{cp}_{base:08x}.bin')}")
                        json.dump({"frame": start + frame, "actors": actors(c)}, open(os.path.join(d, f"cp{cp}.json"), "w"))
            json.dump(track, open(os.path.join(d, "track.json"), "w"))
            print(v, "done at", start + frame, "checkpoints left", todo)
        finally:
            g.stop()
            shutil.copy(max(glob.glob(os.path.join(common.ROOT, "out/build/rel/logs/*.log")), key=os.path.getmtime),
                        os.path.join(d, "game.log"))
