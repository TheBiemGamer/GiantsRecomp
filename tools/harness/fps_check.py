#!/usr/bin/env python3
"""Measures what a player sees at one frame rate, in one launch: camera follow, melee lunge, pause menu
fade and the First Vista cutscene, all against wall time.

  fps_check.py run <exe-dir> <rate> <out.json> [key=value ...]
  fps_check.py report <out.json>...

Keys: res=1280x720, scale=1 (resolution_scale), fix=true (game_step_floor_fix), motion=true
(frame_rate_motion_fix), step=1 (game_step_scale: emulates rate/step FPS in slow motion; all times are then
game seconds), extra="--name=value ..." (more game options). Run it from the repository root under
`gamelock.sh --timing`. The cutscene plays once per launch, so it comes last. The game log holds the
frame-time percentiles (game_clock_log) for the run.
"""
import json, math, os, re, signal, struct, subprocess, sys, time, zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fps_probe import FIGURE, POS, SPAWN, TIMER, Game  # noqa: E402

ROOT = Path.cwd()
INIT_POS = 0x24
REGISTRY, VIEWPORT_META = 0x826F429C, 0x82671378
CUTSCENE = "213_First_Vista_IGC"


def eye(g):
    lst = g.u32(g.u32(REGISTRY) + 0x34)
    vps = g.u32(g.u32(lst + 0x14) + 4 * g.u32(g.u32(VIEWPORT_META) + 0x48))
    vp = g.items(g.u32(vps + 0x08))[0]
    trav = g.u32(g.u32(vp + 0x1C) + 0x30)
    return struct.unpack(">3f", g.read(trav + 0xE0 + 48, 12))


def brightness(path):
    data = Path(path).read_bytes()
    parts = data.split(b"\n", 3)
    px = parts[3]
    return sum(px[::7]) / len(px[::7])


def launch(exe_dir, rate, opts, work, out):
    # The build puts the SDK libraries next to the binary; the SDK folder can hold an older build.
    lib = exe_dir / "lib" if (exe_dir / "lib").exists() else f"{exe_dir}:{ROOT / 'thirdparty/rexglue-sdk/out/linux-amd64'}"
    sock, fig = work / f"ctl-{os.getpid()}.sock", work / f"fig-{os.getpid()}.dump"
    fig.write_bytes(Path(FIGURE).read_bytes()); sock.unlink(missing_ok=True)
    log = work / f"game-{os.getpid()}.log"
    args = ["gamescope", "--backend", "headless", "-W", "1280", "-H", "720", "--", "env",
            f"LD_LIBRARY_PATH={lib}", "SDL_VIDEODRIVER=x11", str(exe_dir / "giantsrecompiled"),
            "--resolution", opts.get("res", "1280x720"), "--resolution_scale", opts.get("scale", "1"),
            "--frame_rate_limit", str(rate), f"--game_step_floor_fix={opts.get('fix', 'true')}",
            f"--frame_rate_motion_fix={opts.get('motion', 'true')}", "--audio_mute", "--physical_input=false", "--portal_mode=software", "--skip_intro", "--game_clock_log=true", "--harness_socket", str(sock),
            # The path hash keeps two sweeps that write the same file names (raw/<id>.part0.json) apart.
            "--user_data_root", str(ROOT / "out/userdata" / f"{Path(out).stem}-{zlib.crc32(str(Path(out).resolve()).encode()):08x}"),
            "--portal_figure", str(fig), "--log_file", str(log), *opts.get("extra", "").split()]
    proc = subprocess.Popen(["systemd-run", "--user", "--scope", "-q", "-p", "MemoryMax=8G", *args], cwd=ROOT,
                            stdout=open(work / f"run-{os.getpid()}.log", "w"), stderr=subprocess.STDOUT,
                            stdin=subprocess.DEVNULL, start_new_session=True)
    # timeout(1) sends SIGTERM: exit through the caller's finally so the game (own session) is stopped too.
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))
    return proc, Game(sock), log


def run(exe_dir, rate, out, opts):
    exe_dir = Path(exe_dir).resolve()
    work = ROOT / "out/probe"; work.mkdir(parents=True, exist_ok=True)
    res = {"rate": rate, "opts": opts}
    proc, g, log = launch(exe_dir, rate, opts, work, out)
    try:
        while True:
            try:
                if g.items(g.sets()[0]): break
            except Exception:
                pass
            time.sleep(0.5)
        ch = g.find("CutsceneHandler")
        clk = lambda: struct.unpack(">f", g.read(ch + TIMER, 4))[0]
        pos = lambda: struct.unpack(">3f", g.read(g.player() + POS, 12))

        def tele(p=SPAWN, dy=0.3):
            g("input none")
            g(f"poke {g.player() + POS:x} " + struct.pack(">3f", p[0], p[1] + dy, p[2]).hex())
            sleep(1.5)

        t0 = time.monotonic()
        while True:  # control starts when the intro ends
            p0 = pos(); g("input up"); time.sleep(1.5); p1 = pos(); g("input none"); time.sleep(0.5)
            if math.dist(p0, p1) > 0.2: break
            if time.monotonic() - t0 > 150: raise RuntimeError("no control")
            time.sleep(1.5)
        step = float(opts.get("step", "1"))
        if step != 1: g(f"set game_step_scale {step}")
        mono = lambda: time.monotonic() * step
        sleep = lambda t: time.sleep(t / step)
        c0, w0 = clk(), time.monotonic(); time.sleep(4); res["clk"] = (clk() - c0) / (time.monotonic() - w0)

        # Camera: walk 2 s, release, follow the eye until it settles.
        res["camera"] = []
        for _ in range(3):
            tele(); s = []; t0 = mono(); g("input up")
            released = False
            while mono() - t0 < 5:
                if not released and mono() - t0 >= 2: g("input none"); released = True
                s.append([mono() - t0, *pos(), *eye(g)]); sleep(0.004)
            res["camera"].append(s)

        # Melee lunge: tap x for 0.1 s, follow the player.
        res["lunge"] = []
        for _ in range(5):
            tele(); s = []; t0 = mono(); g("input x")
            released = False
            while mono() - t0 < 2.0:
                if not released and mono() - t0 >= 0.1: g("input none"); released = True
                s.append([mono() - t0, *pos(), clk()]); sleep(0.003)
            res["lunge"].append(s); sleep(1)

        # Pause menu fade: press start, sample small frames.
        res["pause"] = []
        for i in range(2):
            tele(); s = []; t0 = mono(); g("input start"); sleep(0.1); g("input none")
            while mono() - t0 < 2.0:
                path = work / f"p-{os.getpid()}.ppm"
                g(f"shot {path} 160"); s.append([mono() - t0, brightness(path)])
            res["pause"].append(s)
            g("input start"); sleep(0.1); g("input none"); sleep(2)

        # First Vista cutscene: teleport next to it and time it until its actor is removed.
        a = g.find(CUTSCENE)
        p = struct.unpack(">3f", g.read(a + INIT_POS, 12))
        tele(p, 1.0)
        t0, c0, s = mono(), clk(), []
        while mono() - t0 < 60:
            sets = g.sets()
            where = next((i for i, l in enumerate(sets) if a in g.items(l)), -1)
            s.append([mono() - t0, clk() - c0, where])
            if where == 3: break
            sleep(0.02)
        res["cutscene"] = s
        res["load"] = os.getloadavg()
    except Exception as e:
        res["error"] = repr(e)
    finally:
        try: g("quit")
        except Exception: pass
        try: proc.wait(20)
        except subprocess.TimeoutExpired: os.killpg(proc.pid, 9)
    text = log.read_text(errors="ignore") if log.exists() else ""
    res["steps"] = re.findall(r"Game clock steps: p1 ([\d.]+) ms, p50 ([\d.]+) ms, p99 ([\d.]+) ms", text)
    res["speed"] = re.findall(r"\(\d+ frames, ([\d.]+) FPS\), speed ([\d.]+)", text)
    json.dump(res, open(out, "w")); print("done", out, res.get("error", "ok"))


def metrics(r):
    o = {"rate": r["rate"], "clk": r.get("clk")}
    cam = []
    for s in r.get("camera", []):
        walk = [x for x in s if 1.4 <= x[0] <= 2.0]
        lag = sum(math.dist((x[1], x[3]), (x[4], x[6])) for x in walk) / len(walk)
        stop = [x for x in s if x[0] >= 2.0]
        end = stop[-1]
        settle = next((x[0] - 2.0 for x in stop if math.dist(x[4:7], end[4:7]) < 0.05), float("nan"))
        cam.append((lag, settle, math.dist(stop[0][4:7], end[4:7])))
    if cam:
        o["cam_lag_m"], o["cam_settle_s"], o["cam_drift_m"] = (sum(c[i] for c in cam) / len(cam) for i in range(3))
        o["cam_settle_each"] = " ".join(f"{c[1]:.2f}" for c in cam)
    lg = []
    for s in r.get("lunge", []):
        p0 = s[0][1:4]; end = s[-1][1:4]
        start = next((x[0] for x in s if math.dist(x[1:4], p0) > 0.05), None)
        stop = next((x[0] for x in s if math.dist(x[1:4], end) < 0.05), None)
        if start is not None and stop is not None:
            lg.append((math.dist(p0, end), stop - start))
    if lg:
        o["lunge_m"], o["lunge_s"] = (sum(c[i] for c in lg) / len(lg) for i in range(2))
        o["lunge_m_each"] = " ".join(f"{c[0]:.2f}" for c in lg)
    fd = []
    for s in r.get("pause", []):
        b0, b1 = s[0][1], s[-1][1]
        if abs(b1 - b0) > 2:
            t_open = next(x[0] for x in s if abs(x[1] - b0) >= 0.5 * abs(b1 - b0))
            t_done = next(x[0] for x in s if abs(x[1] - b1) <= 0.15 * abs(b1 - b0))
            fd.append((t_open, t_done - t_open))
    if fd:
        o["pause_open_s"], o["pause_fade_s"] = (sum(c[i] for c in fd) / len(fd) for i in range(2))
    cs = r.get("cutscene", [])
    act = next((x for x in cs if x[2] in (0, 1)), None)
    gone = next((x for x in cs if x[2] == 3), None)
    if act and gone:
        o["cutscene_wall_s"], o["cutscene_clk_s"] = gone[0] - act[0], gone[1] - act[1]
    if r.get("steps"):
        st = [[float(v) for v in x] for x in r["steps"][1:]] or [[float(v) for v in r["steps"][0]]]
        o["step_p1"], o["step_p50"], o["step_p99"] = (sum(x[i] for x in st) / len(st) for i in range(3))
    if r.get("speed"):
        o["fps"] = sum(float(x[0]) for x in r["speed"][1:]) / max(1, len(r["speed"]) - 1)
    return o


def report(paths):
    for p in paths:
        r = json.load(open(p))
        m = metrics(r)
        print(Path(p).name, r.get("opts"), r.get("error") or "",
              " ".join(f"{k}={v:.3f}" if isinstance(v, float) else f"{k}={v}" for k, v in m.items()))


if __name__ == "__main__":
    if sys.argv[1] == "run":
        pos = [a for a in sys.argv[2:] if "=" not in a]
        run(pos[0], int(pos[1]), pos[2], dict(a.split("=", 1) for a in sys.argv[2:] if "=" in a))
    else:
        report(sys.argv[2:])
