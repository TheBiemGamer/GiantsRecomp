#!/usr/bin/env python3
"""Measures the game's speed against wall time at several frame_rate_limit values in one launch.

  fps_probe.py run <exe-dir> <rates> <out.json> [reps] [resolution] [step-scale]
  fps_probe.py report <out.json>...

<exe-dir> holds giantsrecompiled (out/build/rel); the SDK's shared libraries come from <exe-dir>/lib, <exe-dir> or
thirdparty/rexglue-sdk/out/linux-amd64. Run it from the repository
root under `gamelock.sh --timing`. For each rate (changed live through the
harness `set` command) it records: FPS and game clock per wall second while idle, walk speed and
distance for a fixed hold, and the time a 15 m fall takes. Needs the game's spyro.dump figure.
A step scale below 1 multiplies the game's per-frame step by that factor (game_step_scale), which
stands in for a faster frame rate than the machine can reach: the game must then run at that fraction
of real speed, and holds and waits are stretched to match.
GAME_ARGS adds game options, such as `--game_step_floor_fix false`.
"""
import collections, json, math, os, shutil, socket, struct, subprocess, sys, time
from pathlib import Path

ROOT = Path.cwd()
FIGURE = Path(os.environ.get("GIANTS_FIGURE", ROOT.parent / "GiantsRecomp/out/harness/spyro.dump"))
SETS_ROOT, NAME, POS, TIMER = 0x82671848, 0x08, 0x3C, 0xB4
ENGINE_PTR = 0x826F4258  # engine singleton; +96 nominal frame time, +100 raw step
SPAWN = (10.191351890563965, 43.37944030761719, -93.39361572265625)


class Game:
    def __init__(self, sock):
        for _ in range(240):
            try:
                s = socket.socket(socket.AF_UNIX); s.connect(str(sock)); self.f = s.makefile("rw"); return
            except OSError:
                time.sleep(0.5)
        raise RuntimeError("no harness socket")

    def __call__(self, line):
        self.f.write(line + "\n"); self.f.flush()
        d = json.loads(self.f.readline())
        if not d.get("ok"):
            raise RuntimeError(d.get("error"))
        return d

    def read(self, addr, n):
        return bytes.fromhex(self(f"peek {addr:x} {n}")["hex"])

    def u32(self, addr):
        return struct.unpack(">I", self.read(addr, 4))[0]

    def items(self, lst):
        count, data = struct.unpack(">2I", self.read(lst + 8, 4) + self.read(lst + 0x14, 4))
        return list(struct.unpack(f">{count}I", self.read(data, 4 * count))) if count else []

    def sets(self):
        table = self.u32(SETS_ROOT) + 0x1C
        return [self.u32(table + 4 * i) for i in range(4)]  # players, NPCs, inactive, removed

    def player(self):
        return self.items(self.sets()[0])[0]

    def find(self, name):
        for lst in self.sets():
            for a in self.items(lst):
                p = self.u32(a + NAME)
                if p and self.read(p, 96).split(b"\0")[0].decode("latin1") == name:
                    return a


def run(exe_dir, rates, out, reps=3, res="1280x720", scale=1.0):
    exe_dir = Path(exe_dir).resolve()
    lib = exe_dir / "lib" if (exe_dir / "lib").exists() else f"{exe_dir}:{ROOT / 'thirdparty/rexglue-sdk/out/linux-amd64'}"
    work = ROOT / "out/probe"; work.mkdir(parents=True, exist_ok=True)
    sock, fig = work / f"ctl-{os.getpid()}.sock", work / f"fig-{os.getpid()}.dump"
    shutil.copyfile(FIGURE, fig); sock.unlink(missing_ok=True)
    args = ["gamescope", "--backend", "headless", "-W", "1280", "-H", "720", "--", "env",
            f"LD_LIBRARY_PATH={lib}", "SDL_VIDEODRIVER=x11", str(exe_dir / "giantsrecompiled"),
            "--resolution", res, "--resolution_scale", "1", "--frame_rate_limit", str(max(rates)),
            "--audio_mute", "--physical_input=false", "--portal_mode=software", "--skip_intro", "--game_clock_log", "true", "--harness_socket", str(sock),
            "--user_data_root", str(ROOT / "out/userdata" / Path(out).stem),
            "--portal_figure", str(fig), "--log_file", str(work / f"game-{os.getpid()}.log"),
            *os.environ.get("GAME_ARGS", "").split()]
    proc = subprocess.Popen(["systemd-run", "--user", "--scope", "-q", "-p", "MemoryMax=8G", *args], cwd=ROOT,
                            stdout=open(work / f"run-{os.getpid()}.log", "w"), stderr=subprocess.STDOUT,
                            stdin=subprocess.DEVNULL, start_new_session=True)
    res_ = {"rates": rates, "scale": scale, "phases": []}
    g = None
    try:
        g = Game(sock)
        while True:
            try:
                if g.items(g.sets()[0]): break
            except Exception:
                pass
            time.sleep(0.5)
        ch, eng = g.find("CutsceneHandler"), g.u32(ENGINE_PTR)
        box = [g.player()]

        def sample():
            st = g("status")
            pos = struct.unpack(">3f", g.read(box[0] + POS, 12))
            clk = struct.unpack(">f", g.read(ch + TIMER, 4))[0]
            e = struct.unpack(">2f", g.read(eng + 96, 8))
            return [time.monotonic(), st["frame"], clk, *pos, *e]

        def tele(dy=0.3):
            box[0] = g.player(); g("input none")
            g(f"poke {box[0] + POS:x} " + struct.pack(">3f", SPAWN[0], SPAWN[1] + dy, SPAWN[2]).hex())
            time.sleep(1.2)

        def phase(seconds, action=None, at=1.0, release=None):
            box[0] = g.player(); out_, t0, acted, rel = [], time.monotonic(), False, False
            while time.monotonic() - t0 < seconds:
                now = time.monotonic() - t0
                if action and not acted and now >= at: g(action); acted = True
                if release and acted and not rel and now >= release: g("input none"); rel = True
                out_.append(sample()); time.sleep(0.003)
            return out_

        # control starts when the intro ends: nudge until the player moves
        t0 = time.monotonic()
        while True:
            box[0] = g.player(); p0 = sample()[3:6]
            g("input up"); time.sleep(1.5); p1 = sample()[3:6]; g("input none"); time.sleep(0.5)
            if math.dist(p0, p1) > 0.2: break
            if time.monotonic() - t0 > 150: raise RuntimeError("no control")
            time.sleep(1.5)
        if scale != 1.0:
            g(f"set game_step_scale {scale}")
        st = 1 / scale  # slow motion stretches every hold and wait
        for rep in range(reps):
            for r in rates[rep % len(rates):] + rates[:rep % len(rates)]:
                g(f"set frame_rate_limit {r}"); time.sleep(2.0); tele()
                ph = {"rate": r, "rep": rep, "idle": phase(5)}
                for k in ("walkA", "walkB"):
                    tele(); ph[k] = phase(1.0 + 2.2 * st, "input up", 1.0, 1.0 + 0.8 * st)
                for k in ("fallA", "fallB"):
                    tele(); ph[k] = phase(1.0 + 3.5 * st, f"poke {box[0] + POS:x} " +
                                          struct.pack(">3f", SPAWN[0], SPAWN[1] + 15, SPAWN[2]).hex(), 1.0)
                res_["phases"].append(ph); print("phase", r, rep, flush=True)
        res_["load"] = os.getloadavg()
    except Exception as e:
        res_["error"] = repr(e)
    finally:
        try: g("quit")
        except Exception: pass
        try: proc.wait(20)
        except subprocess.TimeoutExpired: os.killpg(proc.pid, 9)
    json.dump(res_, open(out, "w")); print("done", out, res_.get("error", "ok"))


def fit(xs, ys):
    mx, my = sum(xs) / len(xs), sum(ys) / len(ys)
    return sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / sum((x - mx) ** 2 for x in xs)


def metrics(ph, st=1.0):
    s = ph["idle"]; t = [x[0] for x in s]
    o = {"fps": fit(t, [x[1] for x in s]), "clk": fit(t, [x[2] for x in s])}
    for k in ("walkA", "walkB"):
        s = ph[k]; p0 = s[0][3:6]; m0 = next(x for x in s if math.dist(x[3:6], p0) > 0.05)[0]
        w = [x for x in s if m0 + 0.25 * st <= x[0] <= m0 + 0.75 * st]
        o[k + "_speed"] = math.dist(w[0][3:6], w[-1][3:6]) / (w[-1][0] - w[0][0])
        o[k + "_dist"] = math.dist(p0, s[-1][3:6])
    for k in ("fallA", "fallB"):
        # The ground is where the player ends up: the start sample can be mid-settle after the teleport.
        s = ph[k]; base = s[-1][4]; t0 = next(x for x in s if x[4] > base + 5)[0]
        land = next((x for x in s if x[0] > t0 and x[4] < base + 0.05), None)
        o[k + "_t"] = land[0] - t0 if land else float("nan")
        o[k + "_y04"] = min(s, key=lambda x: abs(x[0] - t0 - 0.4 * st))[4] - base
    return o


def report(paths):
    keys = ["fps", "clk", "walkA_speed", "walkB_speed", "walkA_dist", "walkB_dist", "fallA_t", "fallB_t",
            "fallA_y04", "fallB_y04"]
    for p in paths:
        r = json.load(open(p)); by = collections.defaultdict(list)
        for ph in r["phases"]: by[int(ph["rate"])].append(metrics(ph, 1 / r.get("scale", 1.0)))
        print(Path(p).name, "step scale", r.get("scale", 1.0), "load", [round(x, 1) for x in r.get("load", [])], r.get("error") or "")
        print("rate " + " ".join(f"{k:>13}" for k in keys))
        for rate in sorted(by):
            line = f"{rate:>4} "
            for k in keys:
                v = [x[k] for x in by[rate]]; m = sum(v) / len(v); sd = (sum((a - m) ** 2 for a in v) / len(v)) ** .5
                line += f" {m:8.3f}±{sd:.3f}"
            print(line)


if __name__ == "__main__":
    if sys.argv[1] == "run":
        run(sys.argv[2], [int(x) for x in sys.argv[3].split(",")], sys.argv[4],
            int(sys.argv[5]) if len(sys.argv) > 5 else 3, sys.argv[6] if len(sys.argv) > 6 else "1280x720",
            float(sys.argv[7]) if len(sys.argv) > 7 else 1.0)
    else:
        report(sys.argv[2:])
