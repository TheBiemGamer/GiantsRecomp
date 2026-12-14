#!/usr/bin/env python3
"""Shots of the chest prompt (the game's button-mash hint) in Level 213, for checking the button icons.

  input3_hint.py <out-dir> [game options ...]   e.g. --button_prompts=playstation

Boots Level 213 (functional run: wrap in gamelock.sh), waits for control, teleports the player next to a
chest and saves shots while it taps Y. Needs out/figure.src.dump."""
import os, struct, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fps_probe import NAME, POS, Game  # noqa: E402

ROOT = Path.cwd()
out = Path(sys.argv[1]).resolve(); out.mkdir(parents=True, exist_ok=True)
sock = out / "ctl.sock"; sock.unlink(missing_ok=True)
args = ["gamescope", "--backend", "headless", "-W", "1280", "-H", "720", "--", "env",
        f"LD_LIBRARY_PATH={ROOT / 'out/build/rel'}", "SDL_VIDEODRIVER=x11",
        str(ROOT / "out/build/rel/giantsrecompiled"), "--resolution_scale", "1", "--audio_mute", "--physical_input=false", "--portal_mode=software", "--skip_intro",
        "--harness_socket", str(sock), "--harness_exit", "400", "--user_data_root", str(ROOT / "out/userdata" / out.name),
        "--portal_mode", "software", "--portal_figure", str(ROOT / "out/figure.src.dump"), "--log_file", str(out / "game.log"),
        *sys.argv[2:]]
proc = subprocess.Popen(args, cwd=ROOT, stdout=open(out / "run.log", "w"), stderr=subprocess.STDOUT, start_new_session=True)
try:
    g = Game(sock)
    pos = lambda a: struct.unpack(">3f", g.read(a + POS, 12))
    t0 = time.monotonic()
    while True:  # control starts when the intro ends; Y skips it
        try:
            p0 = pos(g.player()); g("input up"); time.sleep(1.5); p1 = pos(g.player()); g("input none")
            if sum((a - b) ** 2 for a, b in zip(p0, p1)) > 0.04:
                break
        except Exception:
            pass
        g("input y 4"); time.sleep(2)
        if time.monotonic() - t0 > 200:
            raise SystemExit("no control")
    chests = []
    for lst in g.sets():
        for a in g.items(lst):
            p = g.u32(a + NAME)
            name = g.read(p, 64).split(b"\0")[0].decode("latin1") if p else ""
            if name.startswith("Chest"):
                chests.append((name, a, pos(a)))
    print("chests:", [(n, tuple(round(v, 1) for v in p)) for n, _, p in chests])
    # Chest(1) sits behind locks and shows no prompt; the third free chest does.
    name, actor, (x, y, z) = [c for c in chests if c[0] == "Chest(3)"][0]
    g("poke %x %s" % (g.player() + POS, struct.pack(">3f", x + 4, y + 0.5, z).hex()))
    time.sleep(4)
    g(f"shot {out / 'near.ppm'} 1280")
    if os.environ.get("INPUT3_DUMP"):  # guest physical memory, 512 MB, while the prompt shows
        g(f"dump A0000000 20000000 {out / 'phys.bin'}")
    for i in range(3):
        g("input y 3"); time.sleep(0.4)
        g(f"shot {out / f'mash{i}.ppm'} 1280")
    time.sleep(12)  # the sprite streams in with the first prompt; the icon sweep finds it within ~4 s
    g(f"shot {out / 'later.ppm'} 1280")
finally:
    try:
        g("quit")
    except Exception:
        pass
    try:
        proc.wait(timeout=30)
    except subprocess.TimeoutExpired:
        os.killpg(proc.pid, 9)
