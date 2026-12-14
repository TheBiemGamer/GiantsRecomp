#!/usr/bin/env python3
"""Boots levels one by one and records which reach gameplay, crash, hang or log a burst of warnings.

Usage: tools/harness/levels.py [level or glob ...] [--jobs 2] [--figure fig.dump] [--out dir]
       tools/harness/levels.py --selftest
With no level it runs every rom/level/*.bld. Each level gets its own rom/ copy (symlinks, with
startLevel changed in alchemy.xml), figure copy and user data folder under out/compat/.
Writes <out>/results.json and contact sheets <out>/contact-NN.png (4 frames per level).
"""
import argparse, fcntl, fnmatch, json, os, re, shutil, signal, socket, statistics, struct, subprocess, sys, threading, time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
SETS_ROOT = 0x82671848  # script actor sets: players, NPCs, inactive, removed (see fps_probe)
APP_PTR = 0x826F4258  # tfbXenonApplication; +0x4C is the pause layer stack sub_821DE2A8 pushes and pops
FATAL = [
    ("unregistered_function", re.compile(r"invalid or unregistered function at guest address (0x[0-9A-Fa-f]+)")),
    ("crash_report", re.compile(r"Crash: .*")),
    ("access_violation", re.compile(r"(?i)access violation.*")),
    ("assert", re.compile(r"(?i)assert(ion)? fail.*")),
    ("critical", re.compile(r"\[critical\].*")),
]
LOG_TIME = re.compile(r"^\[\d{4}-\d\d-\d\d (\d\d):(\d\d):(\d\d(?:\.\d+)?)\] \[(\w+)\]")


def kind(name):
    for prefix, k in [("Level_Hub", "hub"), ("Level_", "story"), ("Challenge_Level", "heroic challenge"),
                      ("Arena_Challenge", "arena challenge"), ("PvP_", "battle"), ("Ship_Part", "ship part"),
                      ("Arena_Mesh", "mesh"), ("challengeMesh", "mesh"), ("Title", "menu"), ("Credits", "menu")]:
        if name.startswith(prefix):
            return k
    return "other"


class Ctl:
    def __init__(self, path):
        s = socket.socket(socket.AF_UNIX)
        s.settimeout(15)
        s.connect(str(path))
        self.f = s.makefile("rw")

    def __call__(self, line):
        self.f.write(line + "\n")
        self.f.flush()
        d = json.loads(self.f.readline())
        if not d.get("ok"):
            raise RuntimeError(d.get("error"))
        return d

    def u32(self, addr):
        return struct.unpack(">I", bytes.fromhex(self(f"peek {addr:x} 4")["hex"]))[0]

    def players(self):
        lst = self.u32(self.u32(SETS_ROOT) + 0x1C)
        return self.u32(lst + 8) if lst else 0

    def player_pos(self):
        lst = self.u32(self.u32(SETS_ROOT) + 0x1C)
        actor = self.u32(self.u32(lst + 0x14))
        return struct.unpack(">3f", bytes.fromhex(self(f"peek {actor + 0x3C:x} 12")["hex"]))

    def paused(self):
        return self.u32(self.u32(self.u32(APP_PTR) + 0x4C) + 8)


class Slot:
    """A functional game slot taken as gamelock.sh takes one, kept for several levels in a row."""
    lock = Path(os.environ.get("XDG_RUNTIME_DIR", "/tmp")) / "giants-recomp.lock"

    def __init__(self):
        self.files, self.since = [], 0.0

    def take(self):
        self.asked = time.monotonic()
        with open(f"{self.lock}.gate", "a") as gate:
            fcntl.flock(gate, fcntl.LOCK_EX)
        main = open(self.lock, "a")
        fcntl.flock(main, fcntl.LOCK_SH)
        while True:
            for i in range(common.slot_count()):
                f = open(f"{self.lock}.slot{i}", "a")
                try:
                    fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    self.files, self.since = [main, f], time.monotonic()
                    return
                except BlockingIOError:
                    f.close()
            time.sleep(2)

    def release(self):
        for f in self.files:
            f.close()
        if self.files:
            common.log_lock("functional", self.since - self.asked, time.monotonic() - self.since)
        self.files = []


def load_string(level):
    # The arena menu (UI_ArenaSelect) loads the arena's floor and backdrop as a second level: "Arena_Mesh_200+Arena_Challenge_200_001".
    m = re.match(r"Arena_Challenge_(\d+)_", level)
    return f"Arena_Mesh_{m[1]}+{level}" if m else level


def rom_farm(level, base):
    # The game's file system does not follow symlinked folders, so each level gets a copy-on-write copy.
    farm = base / f"rom-{level}"
    if not farm.exists():
        subprocess.run(["cp", "-a", "--reflink=always", str(ROOT / "rom"), str(farm)], check=True)
    xml = (ROOT / "rom/alchemy.xml").read_text()
    (farm / "alchemy.xml").write_text(re.sub(r'startLevel = "[^"]*"', f'startLevel = "{load_string(level)}"', xml))
    return farm


def find_game(sock):
    for p in Path("/proc").iterdir():
        try:
            argv = (p / "cmdline").read_bytes().split(b"\0")
            if Path(argv[0].decode()).name == "giantsrecompiled" and str(sock).encode() in argv:
                return int(p.name)
        except (OSError, ValueError, IndexError):
            pass
    return None


def alive(pid):
    try:
        return Path(f"/proc/{pid}/stat").read_text().split(")")[1].split()[0] != "Z"
    except OSError:
        return False


def stop(pid):
    # Other agents run the same binary: only stop a game started from this clone.
    try:
        if Path(os.readlink(f"/proc/{pid}/cwd")).resolve() != ROOT:
            return
        os.kill(pid, signal.SIGTERM)
        for _ in range(50):
            if not alive(pid):
                return
            time.sleep(0.1)
        os.kill(pid, signal.SIGKILL)
    except OSError:
        pass


def scan_log(path):
    res = {"fatal": [], "warnings": 0, "errors": 0, "warning_spikes": [], "top_warnings": []}
    rotated = sorted(path.parent.glob(path.stem + ".*" + path.suffix), key=lambda p: -int(p.suffixes[0][1:]))
    lines = [line for p in rotated + [path] if p.exists() for line in p.read_text(errors="replace").splitlines()]
    bins, counts, seen, t0 = {}, {}, {}, None
    for line in lines:
        m = LOG_TIME.match(line)
        if m:
            t = int(m[1]) * 3600 + int(m[2]) * 60 + float(m[3])
            t0 = t if t0 is None else t0
            if m[4] in ("warning", "error"):
                res["warnings" if m[4] == "warning" else "errors"] += 1
                b = int((t - t0) // 10)
                bins[b] = bins.get(b, 0) + 1
                msg = re.sub(r"0x[0-9A-Fa-f]+|\d+", "#", line[m.end():].split("] ", 2)[-1])[:120]
                counts[msg] = counts.get(msg, 0) + 1
        for name, rx in FATAL:
            f = rx.search(line)
            if f:
                key = f[0][:200]
                if key in seen:
                    seen[key]["count"] += 1
                elif len(res["fatal"]) < 10:
                    seen[key] = {"kind": name, "addr": f[1] if name == "unregistered_function" else None,
                                 "line": line[:300], "count": 1, "t": round(t - t0, 1) if m else None}
                    res["fatal"].append(seen[key])
    if bins:
        med = statistics.median([bins.get(b, 0) for b in range(max(bins) + 1)])
        res["warning_spikes"] = [{"t": b * 10, "count": c} for b, c in sorted(bins.items())
                                 if c >= 50 and c > 5 * max(med, 1)]
    res["top_warnings"] = sorted(counts.items(), key=lambda kv: -kv[1])[:5]
    return res


def run_level(level, a, out):
    d = out / level
    d.mkdir(parents=True, exist_ok=True)
    farm = rom_farm(level, ROOT / "out/compat")
    sock = Path(os.environ.get("XDG_RUNTIME_DIR", "/tmp")) / f"giants-compat-{os.getpid()}-{level}.sock"
    sock.unlink(missing_ok=True)
    userdata = ROOT / "out/userdata" / f"compat-{out.name}-{level}"
    shutil.rmtree(userdata, ignore_errors=True)  # every run starts without a save
    log = d / "game.log"
    for old in d.glob("game*.log"):
        old.unlink()
    portal = ["--portal_mode", "software"]
    if a.figure:
        (d / "figure.dump").write_bytes(Path(a.figure).read_bytes())
        portal += ["--portal_figure", str(d / "figure.dump")]
    else:
        portal += ["--portal_test_figure", "true"]
    b = Path(a.bin).resolve()
    cmd = ["systemd-run", "--user", "--scope", "-q", "-p", "MemoryMax=8G",
           "env", "SDL_VIDEODRIVER=x11", f"LD_LIBRARY_PATH={b.parent}:{ROOT}/thirdparty/rexglue-sdk/out/linux-amd64",
           "gamescope", "--backend", "headless", "-W", a.size.split("x")[0], "-H", a.size.split("x")[1], "--", str(b),
           "--game_data_root", str(farm), "--user_data_root", str(userdata),
           "--audio_mute", "--physical_input=false", "--portal_mode=software",
           "--harness_socket", str(sock), "--log_file", str(log), *portal, *a.game_args]
    r = {"level": level, "kind": kind(level), "reached_gameplay": False, "gameplay_s": None, "crash": False,
         "hang": False, "exit_code": None, "frames": 0, "fps": None, "fps_gameplay": None, "max_stall_s": 0.0,
         "shots": [], "notes": []}
    proc = subprocess.Popen(cmd, cwd=ROOT, stdout=open(d / "stdout.log", "w"), stderr=subprocess.STDOUT,
                            stdin=subprocess.DEVNULL, start_new_session=True)
    pid = None
    while pid is None and proc.poll() is None:
        pid = find_game(sock)
        time.sleep(0.5)
    if pid is None:
        r["notes"].append("game never started")
        r["exit_code"] = proc.wait()
        return r
    start = time.monotonic()
    ctl, frame, last_change, gp = None, 0, start, None
    plan, step = [], 0  # (seconds after gameplay start, action)
    shot_n = 0

    def shot(tag):
        nonlocal shot_n
        p = d / f"{shot_n}-{tag}.ppm"
        shot_n += 1
        try:
            ctl(f"shot {p} 480")
            r["shots"].append(str(p.relative_to(out)))
        except Exception as e:
            r["notes"].append(f"shot {tag} failed: {e}")

    took_pre, last_tap, probe = False, 0.0, None
    while alive(pid):
        now = time.monotonic()
        t = now - start
        try:
            ctl = ctl or Ctl(sock)
            f = ctl("status")["frame"]
            if f != frame:
                frame, last_change = f, now
            if gp is None and frame and t > 30 and now - last_tap > 5 and ctl.players() == 0:
                ctl("input a 5")  # accepts the figure on the battle mode "Press A" screen
                last_tap = now
            if gp is None and frame and ctl.players() > 0:
                if ctl.paused() == 0 and now - last_tap > 2:
                    # In play when the player walks under the stick: cutscenes run unpaused too.
                    pos = ctl.player_pos()
                    if probe and max(abs(x - y) for x, y in zip(pos, probe)) > 0.3:
                        gp, r["reached_gameplay"], r["gameplay_s"] = (now, frame), True, round(t, 1)
                    else:
                        probe, last_tap = pos, now
                        ctl("input up 20" if t < 60 or int(t) % 2 else "input a 5")  # A moves dialogue on
                elif ctl.paused() and now - last_tap > 3 and t > 40:
                    ctl("input a 5")  # moves dialogue boxes on
                    last_tap = now
        except RuntimeError:
            pass  # the game answered with an error, e.g. memory not mapped yet
        except (OSError, ValueError):
            ctl = None
        stall = now - last_change
        r["max_stall_s"] = round(max(r["max_stall_s"], stall), 1)
        if stall >= a.hang + 40 or (stall >= a.hang and t > a.wait + 60):
            r["hang"] = True
            r["notes"].append(f"no new frame for {stall:.0f} s at {t:.0f} s")
            break
        if not took_pre and t >= 30 and ctl:
            shot("30s")
            took_pre = True
        if not plan and (gp or t >= a.wait):
            if not gp:
                r["notes"].append(f"no player after {a.wait} s")
            base = now
            plan = [(base + s, act) for s, act in [
                (5, "shot:start"), (5.2, "input up 90"), (6.5, "input up+x 15"), (8.5, "input x 10"),
                (10, "shot:walk"), (10.2, "input cright 45"), (12, "input left 30"), (14, "shot:camera"),
                (24, "end")]]
        while plan and step < len(plan) and now >= plan[step][0]:
            act = plan[step][1]
            step += 1
            if act == "end":
                break
            try:
                shot(act[5:]) if act.startswith("shot:") else ctl(act)
            except Exception as e:
                r["notes"].append(f"{act}: {e}")
        if plan and step >= len(plan):
            break
        if (d / "game.1.log").exists():  # the logger rotates at 5 MB; a flood like this only comes from a fault loop
            r["notes"].append(f"log flood at {t:.0f} s, stopped")
            break
        if t > a.wait + 90:  # with the hold check in main, a slot is never kept past 10 minutes
            r["notes"].append("slot time limit")
            break
        time.sleep(0.5)
    end = time.monotonic()
    crashed_early = not alive(pid)
    if not crashed_early:
        stop(pid)
    r["exit_code"] = proc.wait()
    sock.unlink(missing_ok=True)
    r["frames"] = frame
    r["fps"] = round(frame / max(end - start, 1), 1)
    if gp and frame > gp[1]:
        r["fps_gameplay"] = round((frame - gp[1]) / max(end - gp[0], 1), 1)
    r.update(scan_log(log))
    r["crash"] = crashed_early or bool([f for f in r["fatal"] if f["kind"] != "critical"])
    if crashed_early:
        r["notes"].append(f"game exited by itself at {end - start:.0f} s")
    for p in d.glob("*.ppm"):  # PPM to PNG, a tenth of the size
        try:
            from PIL import Image
            Image.open(p).save(p.with_suffix(".png"))
            p.unlink()
        except Exception:
            break
    r["shots"] = [s.replace(".ppm", ".png") if (out / s.replace(".ppm", ".png")).exists() else s for s in r["shots"]]
    return r


def status(r):
    s = "CRASH" if r["crash"] else "HANG" if r["hang"] else "ok" if r["reached_gameplay"] else "no player"
    return f"{s}  frames {r['frames']}  fps {r['fps']}"


def contact_sheets(results, out):
    try:
        from PIL import Image, ImageDraw
    except ImportError:
        print("PIL missing: no contact sheet", file=sys.stderr)
        return
    tw, th, lw, rows = 320, 180, 260, 16
    for n in range(0, len(results), rows):
        chunk = results[n:n + rows]
        img = Image.new("RGB", (lw + 4 * tw, th * len(chunk)), (40, 40, 40))
        dr = ImageDraw.Draw(img)
        for i, r in enumerate(chunk):
            y = i * th
            dr.text((6, y + 6), f"{r['level']}\n{r['kind']}\n{status(r)}\ngameplay {r['gameplay_s']} s\n"
                    f"warn {r.get('warnings')} err {r.get('errors')}", fill=(255, 255, 255))
            for j, s in enumerate(r["shots"][:4]):
                try:
                    img.paste(Image.open(out / s).convert("RGB").resize((tw, th)), (lw + j * tw, y))
                    dr.text((lw + j * tw + 4, y + 4), Path(s).stem, fill=(255, 255, 0))
                except OSError:
                    pass
        img.save(out / f"contact-{n // rows + 1:02d}.png")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("levels", nargs="*", help="level names or globs (default: all rom/level/*.bld)")
    ap.add_argument("--jobs", type=int, default=2, help="levels run at once, at most the machine's game slots (common.slot_count())")
    ap.add_argument("--bin", default=str(ROOT / "out/build/rel/giantsrecompiled"))
    ap.add_argument("--figure", default=os.environ.get("GIANTS_FIGURE"),
                    help="figure dump to place (copied per level); default: the all-zero test figure")
    ap.add_argument("--size", default="1280x720", help="window size, WxH")
    ap.add_argument("--wait", type=float, default=150, help="seconds to wait for a player in the level")
    ap.add_argument("--hang", type=float, default=20, help="seconds without a new frame that count as a stall")
    ap.add_argument("--out", type=Path, default=ROOT / "out/compat" / time.strftime("run-%Y%m%d-%H%M%S"))
    ap.add_argument("--hold", type=float, default=360,
                    help="start another level on the same game slot only within this many seconds of taking it")
    ap.add_argument("--resume", action="store_true", help="keep the levels already in <out>/results.json")
    argv = sys.argv[1:]
    # Split at "--" by hand: argparse gives the game options to the levels list otherwise.
    cut = argv.index("--") if "--" in argv else len(argv)
    a = ap.parse_args(argv[:cut])
    a.game_args = argv[cut + 1:]
    names = sorted(p.stem for p in (ROOT / "rom/level").glob("*.bld"))
    if a.levels:
        names = [n for n in names if any(fnmatch.fnmatch(n, g) for g in a.levels)]
    order = ["story", "hub", "heroic challenge", "arena challenge", "battle", "menu", "other", "ship part", "mesh"]
    names.sort(key=lambda n: (order.index(kind(n)), n))  # playable levels first, so a partial run is useful
    if not names:
        sys.exit("no matching level in rom/level")
    a.out.mkdir(parents=True, exist_ok=True)
    results, lock, local = {}, threading.Lock(), threading.local()
    if a.resume and (a.out / "results.json").exists():
        results = {r["level"]: r for r in json.loads((a.out / "results.json").read_text()) if "error" not in r}

    def job(name):
        if name in results:
            return
        slot = local.__dict__.setdefault("slot", Slot())
        # A waiting timing run blocks every new run until this slot is free, so leave between levels.
        if slot.files and (time.monotonic() - slot.since > a.hold or common.timing_waiting()):
            slot.release()
        if not slot.files:
            slot.take()
        try:
            r = run_level(name, a, a.out)
        except Exception as e:
            r = {"level": name, "kind": kind(name), "error": repr(e)}
        with lock:
            results[name] = r
            print(f"{name}: {status(r) if 'error' not in r else r['error']}", flush=True)
            (a.out / "results.json").write_text(json.dumps([results[n] for n in names if n in results], indent=1))

    def worker(chunk):
        for n in chunk:
            job(n)
        if getattr(local, "slot", None):
            local.slot.release()

    threads = [threading.Thread(target=worker, args=(names[i::a.jobs],)) for i in range(a.jobs)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    ordered = [results[n] for n in names if "error" not in results[n]]
    contact_sheets(ordered, a.out)
    print(f"results: {a.out / 'results.json'}")


def selftest():
    import tempfile
    with tempfile.TemporaryDirectory() as t:
        log = Path(t) / "game.log"
        w = "[2026-12-13 12:00:{:02d}.000] [warning] [gpu] [t1] Texture fetch constant 0x1234 bad\n"
        log.write_text("".join(w.format(0) for _ in range(3)) + "".join(w.format(25) for _ in range(80)) +
                       "[2026-12-13 12:00:30.000] [critical] [core] [t1] Call to invalid or unregistered function"
                       " at guest address 0x821D73AC\n")
        r = scan_log(log)
        assert r["warnings"] == 83 and r["warning_spikes"] == [{"t": 20, "count": 80}], r
        assert r["fatal"][0]["kind"] == "unregistered_function" and r["fatal"][0]["addr"] == "0x821D73AC", r
    assert load_string("Arena_Challenge_215_003") == "Arena_Mesh_215+Arena_Challenge_215_003"
    assert load_string("Challenge_Level_000") == "Challenge_Level_000"
    assert kind("Challenge_Level_000") == "heroic challenge" and kind("Level_Hub_2_Stage_1") == "hub"
    print("selftest ok")


if __name__ == "__main__":
    selftest() if sys.argv[1:] == ["--selftest"] else main()
