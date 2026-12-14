#!/usr/bin/env python3
"""Level load timer: runs the game once and logs, every 5 ms, the guest frame, the player count,
file reads, open level files and CPU per thread, while an optional flow drives menus.

Usage: load5_run.py --out <dir> [--level <startLevel>] [--front-end] [--flow <name>] [--seed-save <dir>]
                    [--cache <dir>] [--perf] [--timing] [--seconds s] [--bin <binary>] [--extra "..."]
Writes <out>/timeline.csv, <out>/events.csv (level file opens and closes, player count changes, flow
steps), <out>/log.txt and, with --perf, <out>/perf.data (perf record -g of the game). A load span is
the time from a level file opening to the first frame with a player; load5_report.py prints them.
"""
import argparse
import contextlib
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common  # noqa: E402
import menu as menulib  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SETS_ROOT = 0x82671848  # script actor sets; +0x1C is the player list (see levels.py)


def parse_args():
    p = argparse.ArgumentParser()
    p.add_argument("--out", required=True)
    p.add_argument("--level", default=None, help="startLevel for a copy-on-write rom/ (out/load5/rom-<level>).")
    p.add_argument("--front-end", action="store_true", help="Boot the title screen (out/fe/rom).")
    p.add_argument("--flow", default="", help="Menu flow to play: " + ", ".join(sorted(FLOWS)) + ".")
    p.add_argument("--seed-save", default=None, help="Profile folder copied into the run's user data.")
    p.add_argument("--cache", default=None, help="Shader cache folder, kept between runs.")
    p.add_argument("--seconds", type=float, default=120)
    p.add_argument("--perf", action="store_true", help="Record the game with perf (call graphs).")
    p.add_argument("--timing", action="store_true", help="Run alone (gamelock --timing) for wall-clock numbers.")
    p.add_argument("--keep-save", default=None, help="Copy the run's user data here at the end.")
    p.add_argument("--figure", default=os.path.join(ROOT, "out/figure.src.dump"))
    p.add_argument("--bin", default=common.BIN)
    p.add_argument("--extra", default="")
    p.add_argument("--figures", default=None, help="Folder of figure dumps for the pause menu's Skylanders page.")
    p.add_argument("--shot-every", type=float, default=0, help="Wall seconds between 320 px shots.")
    p.add_argument("--burst", type=float, default=0,
                   help="Seconds of back-to-back 320 px shots after a flow's go, a level file opening and a level's "
                        "script clock starting.")
    return p.parse_args()


class SafeCtl:
    """common.Ctl shared by the poll loop and the flow thread."""

    def __init__(self, ctl):
        self.ctl, self.lock = ctl, threading.Lock()

    def cmd(self, line, timeout=60):
        with self.lock:
            return self.ctl.cmd(line, timeout)


def players(ctl):
    try:
        u32 = lambda a: int(ctl.cmd(f"peek {a:x} 4")["hex"], 16)  # noqa: E731
        lst = u32(u32(SETS_ROOT) + 0x1C)
        return u32(lst + 8) if lst else 0
    except (RuntimeError, OSError, ValueError):
        return -1


def wait_players(ctl, n_min=1, timeout=180):
    end = time.time() + timeout
    while time.time() < end:
        if players(ctl) >= n_min:
            return True
        time.sleep(0.1)
    return False


def wait_no_players(ctl, timeout=60):
    end = time.time() + timeout
    while time.time() < end:
        if players(ctl) == 0:
            return True
        time.sleep(0.05)
    return False


# Flows. Each takes (ctl, menu, note) and returns when its last load is done.
def flow_new_game(ctl, m, note):
    """Title > Story > slot 1 (empty) > difficulty: the Level 213 load from the title. Run it with
    --skip_opening_movie=true, or the opening movie plays before the load."""
    m.title_menu()
    note("title_menu")
    m.focus("Story", "left", tries=4)
    m.open("Choose_Save_Game_Slot_Title")
    m.focus("SG_Slot_(1)", "down", tries=4)
    m.press("a", wait=60)
    for _ in range(10):
        s = m.state()
        if "Difficulty" in s["page"]:
            break
        note(f"page {s['page']} focus {s['focus']}")
        m.press("a", wait=60)
    note("go")
    ctl.cmd("input a 4")
    wait_players(ctl)
    note("player_in")


def flow_story(ctl, m, note):
    """Title > Story > slot 1 (a seeded save): the hub load from the title."""
    m.title_menu()
    note("title_menu")
    m.story(1)
    note("press_story")
    wait_players(ctl)
    note("player_in")


def flow_chapter(ctl, m, note):
    """In a level: Game Paused > Chapter Select > the first chapter > Go: an in-game level reload."""
    wait_players(ctl)
    time.sleep(8)
    m.pause_menu()
    m.focus("Chapter Select", "left", tries=8)
    m.open("UI_LevelSelect_Title")
    m.press("a", wait=45)
    m.focus("UI_LevelSelect_Go_Button", "left", tries=3)
    note("go")
    ctl.cmd("input a 4")
    wait_no_players(ctl)
    wait_players(ctl)
    note("player_in")


GRID = ["Life", "Earth", "Water", "Magic", "On the portal", "Tech", "Fire", "Air", "Undead"]


def flow_swap(ctl, m, note):
    """In a level: Game Paused > Skylanders > Tech > the first figure (Bouncer, from --figures): a figure swap."""
    wait_players(ctl)
    time.sleep(8)
    m.pause_menu()
    for _ in range(8):
        if m.state()["focus_text"] == "Skylanders":
            break
        m.press("right", wait=30)
    m.press("a", wait=90)
    for _ in range(6):
        f = m.state()["focus_text"]
        cur = next((i for i, c in enumerate(GRID) if f.startswith(c)), -1)
        want = GRID.index("Tech")
        if cur == want or cur < 0:
            break
        m.press("down" if want // 3 > cur // 3 else "up" if want // 3 < cur // 3 else "right" if want > cur else "left", wait=25)
    note(f"grid {m.state()['focus_text']}")
    m.press("a", wait=90)
    note(f"pick {m.state()['focus_text']}")
    m.press("a", wait=90)
    m.press("b", wait=60)
    note("resume")
    ctl.cmd("input b 4")
    time.sleep(25)
    note("swap_settled")


FLOWS = {"new_game": flow_new_game, "story": flow_story, "chapter": flow_chapter, "swap": flow_swap}


def first_player(ctl):
    try:
        u32 = lambda a: int(ctl.cmd(f"peek {a:x} 4")["hex"], 16)  # noqa: E731
        lst = u32(u32(SETS_ROOT) + 0x1C)
        return u32(u32(lst + 0x14)) if lst and u32(lst + 8) else 0
    except (RuntimeError, OSError, ValueError):
        return -1


def open_level_files(pid):
    out = set()
    try:
        for fd in os.listdir(f"/proc/{pid}/fd"):
            try:
                t = os.readlink(f"/proc/{pid}/fd/{fd}")
            except OSError:
                continue
            if "/level/" in t or "/character/" in t:
                out.add(t.rsplit("/", 2)[-2] + "/" + t.rsplit("/", 1)[-1])
    except OSError:
        pass
    return out


def proc_io(pid):
    d = {}
    try:
        for line in open(f"/proc/{pid}/io"):
            k, v = line.split(":")
            d[k] = int(v)
    except OSError:
        pass
    return d


def thread_cpu(pid):
    out = {}
    try:
        for tid in os.listdir(f"/proc/{pid}/task"):
            try:
                st = open(f"/proc/{pid}/task/{tid}/stat").read()
            except OSError:
                continue
            name = st[st.index("(") + 1:st.rindex(")")]
            f = st[st.rindex(")") + 2:].split()
            out[name] = out.get(name, 0) + int(f[11]) + int(f[12])
    except OSError:
        pass
    return out


def level_rom(level):
    farm = os.path.join(ROOT, "out/load5", f"rom-{level}")
    if not os.path.exists(farm):
        os.makedirs(os.path.dirname(farm), exist_ok=True)
        subprocess.run(["cp", "-a", "--reflink=always", os.path.join(ROOT, "rom"), farm], check=True)
    xml = open(os.path.join(ROOT, "rom/alchemy.xml")).read()
    m = re.match(r"Arena_Challenge_(\d+)_", level)
    load = f"Arena_Mesh_{m[1]}+{level}" if m else level
    path = os.path.join(farm, "alchemy.xml")
    with open(path + ".new", "w") as f:
        f.write(re.sub(r'startLevel = "[^"]*"', f'startLevel = "{load}"', xml))
    os.replace(path + ".new", path)
    return farm


def main():
    a = parse_args()
    out = os.path.abspath(a.out)
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    user = os.path.join(out, "user")
    os.makedirs(user)
    if a.seed_save:
        menulib.seed_save(user, a.seed_save)
    if a.figures:
        shutil.copytree(a.figures, os.path.join(user, "figures"))
    cache = os.path.abspath(a.cache) if a.cache else os.path.join(out, "cache")
    os.makedirs(cache, exist_ok=True)
    figure = os.path.join(out, "figure.dump")
    shutil.copy(a.figure, figure)
    # A socket path must stay under 108 bytes, so it lives in the runtime folder.
    sock = os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/tmp"), f"load5-{os.getpid()}.sock")
    data = common.front_end_rom() if a.front_end else level_rom(a.level) if a.level else os.path.join(ROOT, "rom")
    log = os.path.join(out, "log.txt")
    args = [f"--game_data_root={data}", f"--user_data_root={user}", f"--cache_root={cache}",
            f"--portal_figure={figure}", "--portal_mode=software", f"--harness_socket={sock}", f"--log_file={log}",
            f"--harness_exit={int(a.seconds) + 30}"] + a.extra.split()
    os.environ["MESA_SHADER_CACHE_DIR"] = os.path.join(cache, "mesa")

    # GAME_SLOT_HELD=1: the caller already holds a slot through gamelock.sh.
    held = os.environ.get("GAME_SLOT_HELD") == "1"
    with contextlib.nullcontext() if held else common.lock(timing=a.timing):
        game = common.Game(args, os.path.join(out, "stdout.txt"), binary=a.bin)
        t0 = time.monotonic()
        tl = open(os.path.join(out, "timeline.csv"), "w")
        ev = open(os.path.join(out, "events.csv"), "w")
        tl.write("t,frame,gpu_frame,players,syscr,rchar,cpu_main,cpu_total,top_thread,top_ticks\n")
        ev.write("t,kind,detail\n")
        evlock = threading.Lock()

        burst = {"until": 0.0}

        def note(kind, detail=""):
            if a.burst and (kind == "script_clock" or (kind == "flow" and detail == "go") or
                            (kind == "open" and detail.startswith("level/"))):
                burst["until"] = time.monotonic() - t0 + a.burst
            with evlock:
                ev.write(f"{time.monotonic() - t0:.4f},{kind},{detail}\n")
                ev.flush()

        pid = None
        while pid is None and time.monotonic() - t0 < 30:
            pid = game.game_pid()
            time.sleep(0.01)
        note("pid", str(pid))
        note("t0", f"{t0:.4f}")
        perf = None
        if a.perf and pid:
            perf = subprocess.Popen(["perf", "record", "-F", "499", "-g", "-p", str(pid), "-o",
                                     os.path.join(out, "perf.data")],
                                    stdout=subprocess.DEVNULL, stderr=open(os.path.join(out, "perf.txt"), "w"))
        ctl = SafeCtl(common.Ctl(sock, game))
        note("socket")
        flow_err = []
        if a.flow:
            m = menulib.Menu(ctl, log)

            def run_flow():
                try:
                    FLOWS[a.flow](ctl, m, lambda d: note("flow", d))
                    note("flow", "done")
                except Exception as e:  # noqa: BLE001
                    flow_err.append(repr(e))
                    note("flow", f"error {e!r}"[:200])
            threading.Thread(target=run_flow, daemon=True).start()

        last_files, last_players, last_cpu = set(), None, {}
        clock_seen, next_shot, last_actor = False, 0.0, None
        os.makedirs(os.path.join(out, "shots"), exist_ok=True)
        i = 0
        try:
            while game.alive():
                t = time.monotonic() - t0
                if t > a.seconds:
                    break
                try:
                    st = ctl.cmd("status", timeout=5)
                except (RuntimeError, OSError, ValueError):
                    st = None
                pl = players(ctl) if st else -1
                if pl != last_players and pl >= 0:
                    note("players", str(pl))
                    if pl == 0:
                        clock_seen = False
                    last_players = pl
                if st and i % 4 == 0:
                    actor = first_player(ctl)
                    if actor != last_actor and actor >= 0:
                        note("actor", f"{actor:x}")
                        last_actor = actor
                if st and not clock_seen and i % 20 == 0:
                    with ctl.lock:
                        gs = common.game_state(ctl.ctl)
                    if gs["script_clock"] and gs["script_clock"] < 5:
                        note("script_clock", str(gs["script_clock"]))
                        clock_seen = True
                if st and t < burst["until"]:
                    try:
                        ctl.cmd("shot " + os.path.join(out, "shots", f"{t:07.3f}_{st['frame']}.ppm") + " 320", timeout=5)
                    except (RuntimeError, OSError, ValueError):
                        pass
                elif st and a.shot_every and t >= next_shot:
                    try:
                        ctl.cmd(f"shot {os.path.join(out, 'shots', f'{t:07.2f}.ppm')} 320", timeout=5)
                    except (RuntimeError, OSError, ValueError):
                        pass
                    next_shot = t + a.shot_every
                if i % 4 == 0:
                    files = open_level_files(pid)
                    for f in sorted(files - last_files):
                        note("open", f)
                    for f in sorted(last_files - files):
                        note("close", f)
                    last_files = files
                io = proc_io(pid)
                cpu = thread_cpu(pid) if i % 20 == 0 else None
                row = [f"{t:.4f}", st["frame"] if st else -1, st.get("gpu_frame", -1) if st else -1, pl,
                       io.get("syscr", ""), io.get("rchar", "")]
                if cpu is not None:
                    delta = {k: v - last_cpu.get(k, 0) for k, v in cpu.items()}
                    top = max(delta, key=delta.get) if delta else ""
                    row += [cpu.get("giantsrecompile", 0), sum(cpu.values()), top, delta.get(top, 0)]
                    last_cpu = cpu
                else:
                    row += ["", "", "", ""]
                tl.write(",".join(map(str, row)) + "\n")
                if i % 200 == 0:
                    note("loadavg", open("/proc/loadavg").read().split()[0])
                i += 1
                time.sleep(0.005)
        finally:
            with open(os.path.join(out, "threads.json"), "w") as f:
                json.dump(thread_cpu(pid) if pid else {}, f, indent=1)
            if perf:
                perf.send_signal(signal.SIGINT)
                try:
                    perf.wait(60)
                except subprocess.TimeoutExpired:
                    perf.kill()
            if a.keep_save:
                shutil.rmtree(a.keep_save, ignore_errors=True)
                shutil.copytree(user, a.keep_save)
            game.stop()
            with contextlib.suppress(OSError):
                os.unlink(sock)
            tl.close()
            ev.close()
    print(out, "flow error: " + flow_err[0] if flow_err else "")


if __name__ == "__main__":
    sys.exit(main())
