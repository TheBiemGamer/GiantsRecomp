#!/usr/bin/env python3
"""Smoke test of the player paths that broke in play: one command, a PASS/FAIL table, about 6 minutes.

    smoke.py [--bin <binary>] [--figures <dir>] [--out <dir>] [--only step,...] [-- game options]

Steps: boot to the title; new save into Level 213 (the portal prompt opens the figure library); pick a
figure in the library; Skylander Info pages incl. Hats; on a fresh game, one Start opens the pause menu
after the pick; swap to a second figure at 120 FPS; walk speed after the
swap at 120 and 30 FPS (FAIL when 120 is over 10 % slower per game second, or per wall second when the
machine held 120); Skylanders > Earth > + New Skylander;
pause > Settings and each of its pages, opened with one A and closed with one B; back to play.

Every step runs under health.Health: an access-violation flood, a frame stall or a crash fails the step;
the game is then killed by PID, the last 200 log lines and a shot are saved, and the next steps run on a
fresh game that boots Level 213 and picks the figure (recovery). Each game gets its own --user_data_root
with copies of the figure files, the software portal and an empty portal. Takes a functional game slot per
game. Writes <out>/results.json, shots and logs (default out/smoke/<time>/); exits 1 on a FAIL.
"""
import argparse
import contextlib
import glob
import json
import math
import os
import shutil
import signal
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import blank_figure  # noqa: E402
import common  # noqa: E402
import health  # noqa: E402
import menu  # noqa: E402

GRID_PAGE, CAROUSEL_PAGE, PAUSE_PAGE = "Sky2CollectionMenu_Title", "Sky2CollectionMenu_TitleAll", "Game Paused"
SETTINGS_PAGE, INFO_PAGE = "Options_PlayMenu_Title", "Title_Statsmenu"
SPAWN = (10.191351890563965, 43.37944030761719, -93.39361572265625)  # Level 213 player start (fps_probe.py)
IN_PLAY = ("", "PortalPrompt_AtoJoin")  # no page, or player 2's join prompt


class Menu(menu.Menu):
    """menu.Menu that waits through the watchdog and takes the menu root from it (the log rotates)."""

    def __init__(self, s):
        super().__init__(s.ctl, None)
        self.h = s.h

    def root(self):
        self._root = self._root or self.h.menu_root
        return super().root()

    def wait(self, frames, timeout=120):
        self.h.wait(frames, timeout)

    def seek(self, text, keys=("right", "down", "left", "up"), n=5, exact=True, cycle=False):
        """Moves focus until the focused item's key or text is text (contains it unless exact). Presses
        each key n times in turn, or with cycle each key once per round (for grids)."""
        order = [None] + ([*keys] * n if cycle else [k for k in keys for _ in range(n)])
        for k in order:
            if k:
                self.press(k, wait=20)
            s = self.state()
            if text in (s["focus"], s["focus_text"]) or not exact and text in s["focus_text"]:
                return s
        raise AssertionError(f"no item {text!r} on page {self.state()['page']!r}")

    def expect(self, button, page, wait=60):
        """One press must reach this page: a menu that needs a second press fails here."""
        s = self.press(button, wait=wait)
        if s["page"] != page:
            # Give a slow load 3 s more before calling it a missed press.
            self.h.sleep(3)
            s = self.state()
        if s["page"] != page:
            raise AssertionError(f"{button} gave page {s['page']!r}, want {page!r}")
        return s


class Session:
    """One game: a slot, a private user data folder with copies of the figure files, the watchdog."""

    def __init__(self, a, name, rom=None, extra=()):
        """rom: a game data folder (default rom/, which boots Level 213)."""
        self.a, self.name, self.figure, self.fps = a, name, "", 30
        self.dir = common.fresh_dir(os.path.join(a.out, name))
        self.user = common.user_data(f"smoke-{os.path.basename(a.out)}-{name}")
        shutil.copytree(a.figures, os.path.join(self.user, "figures"))
        self.log = os.path.join(self.dir, "game.log")
        self.stack = contextlib.ExitStack()
        self.stack.enter_context(common.lock())
        args = ["--harness_socket", os.path.join(self.dir, "ctl.sock"), "--user_data_root", self.user,
                f"--log_file={self.log}", "--harness_exit", "900", *extra, *a.game_args]
        if rom:
            args += ["--game_data_root", rom]
        self.game = common.Game(args, os.path.join(self.dir, "game.out"), binary=a.bin)
        try:
            self.ctl = common.Ctl(os.path.join(self.dir, "ctl.sock"), self.game)
        except Exception:
            self.game.stop()
            self.stack.close()
            raise
        self.h = health.Health(self.ctl, self.log, self.game, av_limit=a.av_limit, stall_s=a.stall)
        self.m = Menu(self)

    def shot(self, name):
        return health.shot(self.ctl, os.path.join(self.dir, name + ".png"))

    def close(self):
        with contextlib.suppress(Exception):
            self.h.kill()
        self.stack.close()

    def figures(self):
        return sorted(os.path.relpath(f, self.user) for f in glob.glob(os.path.join(self.user, "figures", "**", "*.dump"), recursive=True))

    # Library.
    def grid_to(self, element):
        """Moves focus on the library's 3x3 element grid to the card whose text starts with element."""
        end = time.time() + 20
        texts = []  # the grid takes focus and fills its cards a moment after it shows
        while time.time() < end and not (self.m.state()["focus_text"] and any(t.startswith(element) for t in texts)):
            self.h.sleep(0.5)
            texts = [i["text"] for i in self.m.items()]
        if not any(t.startswith(element) for t in texts):
            raise AssertionError(f"no grid card {element!r} in {texts}")
        for _ in range(6):
            cur = next((i for i, t in enumerate(texts) if t == self.m.state()["focus_text"]), -1)
            want = next(i for i, t in enumerate(texts) if t.startswith(element))
            if cur == want:
                return
            if cur < 0:
                raise AssertionError(f"focus {self.m.state()} is not on the grid {texts}")
            k = "down" if want // 3 > cur // 3 else "up" if want // 3 < cur // 3 else "right" if want > cur else "left"
            self.m.press(k, wait=20)
        raise AssertionError(f"grid card {element!r} not reached")

    def carousel_pick(self, element, figure):
        self.grid_to(element)
        self.m.expect("a", CAROUSEL_PAGE)
        self.m.seek(figure, ("right",), 12, exact=False)
        self.pick_a()

    def pick_a(self):
        """A on a carousel figure goes back to the grid, or on newer builds closes every menu."""
        st = self.m.press("a", wait=90)
        if st["page"] not in (GRID_PAGE, *IN_PLAY):
            raise AssertionError(f"A on the figure gave page {st['page']!r}")

    def centre(self):
        """The figure the grid's centre card names (its title is the player), from the game log."""
        self.h.sleep(1)
        found = [line.rsplit("'", 2)[-2] for line in open(self.log, errors="replace") if "centre card for player" in line]
        return found[-1] if found else None

    def to_play(self):
        """Closes menus with B (Start on the pause menu, A on a Yes/No question) until none is open."""
        for _ in range(6):
            st = self.m.state()
            if st["page"] in IN_PLAY:
                return
            self.m.press("start" if st["page"] == PAUSE_PAGE else "a" if st["focus"].startswith("Prompt_") else "b", wait=60)
        raise AssertionError(f"menus did not close: {self.m.state()}")

    def pause_item(self, text, page):
        # Presses Start until the pause menu opens; step_pause_after_pick checks that one press does.
        if self.m.state()["page"] != PAUSE_PAGE:
            self.m.pause_menu(tries=4)
        self.m.seek(text, ("right", "left"), 8)
        return self.m.expect("a", page, wait=90)

    # Player.
    def player(self):
        lst = self.ctl.u32(self.ctl.u32(common.ACTOR_SETS_ROOT) + 0x1C)
        players = common._list_items(self.ctl, lst)
        return players[0] if players else 0

    def set_fps(self, rate):
        self.ctl.cmd(f"set frame_rate_limit {rate}")
        self.fps = rate or 30

    def walk(self, frames):
        """Holds the stick forward for frames at 30 FPS (as long at any rate); returns how far the player moved."""
        frames = frames * self.fps // 30
        p0 = common.player_position(self.ctl)
        self.ctl.cmd(f"input ly=1.0 {frames}")
        self.h.wait(frames + 5)
        p1 = common.player_position(self.ctl)
        return math.dist(p0, p1) if p0 and p1 else 0.0


def clock_actor(ctl):
    """Address of the CutsceneHandler actor, whose +0xB4 is the level script clock (game seconds)."""
    table = ctl.u32(common.ACTOR_SETS_ROOT) + 0x1C
    for i in range(4):
        for a in common._list_items(ctl, ctl.u32(table + 4 * i)):
            if common._cstr(ctl, ctl.u32(a + common.ACTOR_NAME)) == "CutsceneHandler":
                return a
    raise AssertionError("no CutsceneHandler actor")


def speed(samples):
    """Least-squares slope of distance from the first sample against game seconds."""
    t = [c for c, _ in samples]
    d = [math.dist(samples[0][1], p) for _, p in samples]
    mt, md = sum(t) / len(t), sum(d) / len(d)
    den = sum((x - mt) ** 2 for x in t)
    return sum((x - mt) * (y - md) for x, y in zip(t, d)) / den if den else 0.0


def walk_speed(s, rate, reps=2):
    """Walk speed from the spawn point at a frame rate limit, in units per game second and per wall
    second, and the FPS."""
    ctl = s.ctl
    s.set_fps(rate)
    s.h.sleep(2)
    f0, t0 = s.h.poll()["frame"], time.time()
    s.h.sleep(2)
    fps = (s.h.poll()["frame"] - f0) / (time.time() - t0)
    clk, out = clock_actor(ctl), []
    for _ in range(reps):
        pl = s.player()
        ctl.cmd(f"poke {pl + common.ACTOR_POS:x} " + struct.pack(">3f", SPAWN[0], SPAWN[1] + 0.3, SPAWN[2]).hex())
        s.h.sleep(1.2)
        ctl.cmd(f"input ly=1.0 {int(1.6 * max(30, min(rate, fps * 1.2)))}")
        samples, end = [], time.time() + 1.4
        while time.time() < end:
            c = struct.unpack(">f", ctl.peek(clk + common.ACTOR_SCRIPT_TIMER, 4))[0]
            samples.append((c, time.time(), common.player_position(ctl)))
            time.sleep(0.01)
        ctl.cmd("input none")
        c0 = samples[0][0]
        # Skip the first 0.3 game seconds (speeding up) and stop before the hold ends.
        w = [x for x in samples if c0 + 0.3 <= x[0] <= c0 + 1.1]
        out.append((speed([(c, p) for c, _, p in w]), speed([(t, p) for _, t, p in w])))
        s.h.sleep(0.5)
    return sum(g for g, _ in out) / len(out), sum(r for _, r in out) / len(out), fps


# Steps. Each returns a detail string or raises (AssertionError, health.Unhealthy).
def step_boot(s):
    st = s.m.title_menu()
    return f"title menu at frame {s.h.poll()['frame']}, focus {st['focus_text']!r}"


def step_new_save(s):
    s.m.seek("Story", ("left",), 4)
    s.m.expect("a", "Choose_Save_Game_Slot_Title")
    s.m.seek("SG_Slot_(1)", ("up",), 4)
    s.m.expect("a", "UI_Difficulty_Title")
    s.m.press("a", wait=60)
    end = time.time() + s.a.load_wait
    while time.time() < end:  # A skips the opening movie and moves the level intro on
        if s.m.state()["page"] == GRID_PAGE:
            return f"library open at the portal prompt, frame {s.h.poll()['frame']}"
        s.ctl.cmd("input a 6")
        s.h.sleep(8)
    raise AssertionError(f"no figure library at the portal prompt after {s.a.load_wait:.0f} s: {s.m.state()}")


def step_pick(s):
    if s.m.state()["page"] != GRID_PAGE:
        raise AssertionError(f"library not open: {s.m.state()}")
    s.carousel_pick("Fire", "Eruptor")
    s.to_play()
    s.h.sleep(8)
    d = s.walk(45)
    if d < 1:
        raise AssertionError(f"player moved {d:.2f} after the pick")
    s.figure = "Eruptor"
    return f"Eruptor picked, walked {d:.1f}"


def step_pause_after_pick(s):
    """The first Start after a library pick must open the pause menu."""
    s.to_play()
    s.m.expect("start", PAUSE_PAGE, wait=90)
    s.m.press("start", wait=60)
    if s.m.state()["page"] not in IN_PLAY:
        raise AssertionError(f"Start on the pause menu left {s.m.state()['page']!r} open")
    return "one Start opened the pause menu, one closed it"


def step_info(s):
    s.to_play()
    s.m.expect("back", INFO_PAGE, wait=90)
    opened = []
    for key in [i["key"] for i in s.m.items()]:
        s.m.seek(key, cycle=True)
        st = s.m.press("a", wait=60)
        if st["page"] == INFO_PAGE:
            raise AssertionError(f"A on {key} did not open a page")
        s.shot(f"info_{key.split('_')[-1].lower()}")
        s.m.expect("b", INFO_PAGE)
        s.h.wait(30)
        opened.append(f"{key.split('_')[-1]}>{st['page']}")
    s.m.press("b", wait=60)
    s.to_play()
    return ", ".join(opened)


def step_swap(s):
    """Swaps at the high frame rate: the slow walk players saw followed a swap at a high FPS."""
    s.to_play()
    s.set_fps(s.a.high_fps)
    s.pause_item("Skylanders", GRID_PAGE)
    before = s.centre()
    s.grid_to("Magic")
    s.m.expect("a", CAROUSEL_PAGE)
    s.m.seek("Spyro", ("right",), 12, exact=False)
    # Timed from the A that closes the menus: pick_a's 90-frame wait made it 3 s later at 30 FPS than at 120.
    swapped = time.time()
    s.pick_a()
    s.to_play()
    s.h.sleep(max(0.0, swapped + 9 - time.time()))
    d = s.walk(45)
    # A slow start after the swap is what players saw: time until a 1 s hold walks 3 units.
    moved = d >= 3
    while not moved and time.time() - swapped < 30:
        moved = s.walk(30) >= 3
    since = f"walks again {time.time() - swapped:.0f} s after the swap" if moved else "does not walk 30 s after the swap"
    # The grid's portal card is rebuilt when the library opens, so read it there.
    s.pause_item("Skylanders", GRID_PAGE)
    after = s.centre()
    s.to_play()
    if after == "Spyro":
        s.figure = after
    detail = (f"at {s.fps} FPS: portal card {before!r} -> {after!r}; walked {d:.2f} in a 1.5 s hold 9 s after "
              f"the swap (about 7 at 30 FPS), {since}")
    if after != "Spyro" or d < 3:
        raise AssertionError(detail)
    return detail


def step_walk_speed(s):
    """Per game second the walk must not slow down at the high rate; per wall second neither, when the
    machine held that rate (a shared machine may not)."""
    s.to_play()
    hi = s.a.high_fps
    vhi, whi, fhi = walk_speed(s, hi)
    v30, w30, f30 = walk_speed(s, 30)
    s.set_fps(0)
    detail = (f"{s.figure}, per game s / per wall s: 30 FPS {v30:.2f} / {w30:.2f} at {f30:.0f} FPS; "
              f"{hi} FPS {vhi:.2f} / {whi:.2f} at {fhi:.0f} FPS ({vhi / max(v30, 1e-9) - 1:+.0%} / {whi / max(w30, 1e-9) - 1:+.0%})")
    held = fhi >= 0.9 * hi
    if v30 < 1 or vhi < 0.9 * v30 or (held and whi < 0.9 * w30):
        raise AssertionError(detail)
    return detail + ("" if held else f"; wall speed not judged: {fhi:.0f} of {hi} FPS")


def step_create(s):
    """Earth's carousel ends with "+ New Skylander", which shows the create carousel; an element without figures
    shows the create carousel itself. A on the create carousel makes its focused (first) character."""
    s.to_play()
    files = s.figures()
    s.pause_item("Skylanders", GRID_PAGE)
    s.grid_to("Earth")
    s.m.expect("a", CAROUSEL_PAGE)
    s.h.sleep(1)
    opened = [line for line in open(s.log, errors="replace") if "portal picker: element " in line]
    if opened and opened[-1].rstrip().endswith("figures"):
        options = s.m.set_items(s.m.member(s.m.page_def(), "menu options"))

        def focus():
            return s.m.get(s.m.root(), "input scratch", "selection cur", "item def")

        for _ in range(len(options)):
            if focus() == options[-1]:
                break
            s.m.press("right", wait=20)
        s.m.press("a", wait=120)
        s.h.sleep(1)
    name = s.m.state()["focus_text"].lstrip("0")
    s.pick_a()
    s.to_play()
    s.h.sleep(6)
    new = sorted(set(s.figures()) - set(files))
    d = s.walk(45)
    if not new or d < 1:
        raise AssertionError(f"created {name}: new files {new}, walked {d:.2f}")
    s.figure = name
    return f"created {name} ({', '.join(new)}), walked {d:.1f}"


def step_settings(s):
    s.to_play()
    s.pause_item("Settings", SETTINGS_PAGE)
    top = s.m.items()
    seen = []

    def visit(item, parent_items):
        s.m.seek(item["key"] if item["text"] == "" else item["text"])
        st = s.m.press("a", wait=60)
        items = s.m.items()
        if items == parent_items:
            raise AssertionError(f"A on {item['text']!r} did not open its page")
        s.shot("settings_" + item["text"].lower().replace(" ", "_"))
        seen.append(item["text"])
        return st, items

    for it in top:
        _, items = visit(it, top)
        if it["text"] == "PC Settings":
            for sub in items:
                visit(sub, items)
                s.m.press("b", wait=60)
                if s.m.items() != items:
                    raise AssertionError(f"B on PC Settings > {sub['text']} did not go back")
        s.m.press("b", wait=60)
        if s.m.state()["page"] != SETTINGS_PAGE:
            raise AssertionError(f"B on {it['text']} did not go back to Settings: {s.m.state()}")
    return "opened and closed " + ", ".join(seen)


def step_play(s):
    s.m.press("b", wait=60)
    if s.m.state()["page"] == PAUSE_PAGE:
        s.m.press("start", wait=60)
    if s.m.state()["page"] not in IN_PLAY:
        raise AssertionError(f"menus still open: {s.m.state()}")
    f0 = s.h.poll()["frame"]
    d = s.walk(60)
    s.h.sleep(5)
    if d < 1:
        raise AssertionError(f"player moved {d:.2f}")
    return f"in play, walked {d:.1f}, {s.h.poll()['frame'] - f0} frames"


# (name, function, game): "title" runs on the game booted to the title; "fresh" on a new game in
# Level 213 that has just picked a figure; "play" on the current game, or a new one after a failure.
# Skylander Info comes before any Start: a Start after the pick hid the Hats hang (runs r3, r4).
STEPS = [("boot to title", step_boot, "title"), ("new save to Level 213", step_new_save, "title"),
         ("library pick", step_pick, "play"), ("Skylander Info pages", step_info, "play"),
         ("Start after the pick", step_pause_after_pick, "fresh"), ("swap figure", step_swap, "play"),
         ("walk speed after swap", step_walk_speed, "play"), ("create figure", step_create, "play"),
         ("settings pages", step_settings, "play"), ("back to play", step_play, "play")]


def recover(a, n, cur):
    """A fresh game in Level 213 with Eruptor picked from the library, for the steps after a failure.
    cur[0] holds it as soon as it starts, so a failed recovery is still closed."""
    s = cur[0] = Session(a, f"recover{n}")
    end = time.time() + a.load_wait
    while s.m.state()["page"] != GRID_PAGE:
        if time.time() > end:
            raise health.Unhealthy(f"recovery: no library at the prompt: {s.m.state()}")
        s.h.sleep(3)
    s.h.sleep(2)
    step_pick(s)
    return s


def make_figures(path):
    """Spyro from out/figure.src.dump and a blank Eruptor: two figures in two elements."""
    common.fresh_dir(path)
    shutil.copyfile(os.path.join(common.ROOT, "out/figure.src.dump"), os.path.join(path, "spyro.dump"))
    open(os.path.join(path, "eruptor.dump"), "wb").write(blank_figure.blank(9))
    return path


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bin", default=common.BIN)
    ap.add_argument("--figures", help="folder of figure dumps for the library (default: Spyro and Eruptor)")
    ap.add_argument("--out", default=os.path.join(common.ROOT, "out/smoke", time.strftime("%Y%m%d-%H%M%S")))
    ap.add_argument("--only", help="comma list of step numbers to run (1-based); recovery covers the rest")
    ap.add_argument("--av-limit", type=int, default=50, help="access violations that fail a step")
    ap.add_argument("--stall", type=float, default=25, help="seconds without a new frame that fail a step")
    ap.add_argument("--high-fps", type=int, default=120)
    ap.add_argument("--load-wait", type=float, default=240, help="seconds to reach the portal prompt")
    argv = sys.argv[1:]
    cut = argv.index("--") if "--" in argv else len(argv)
    a = ap.parse_args(argv[:cut])
    a.game_args = argv[cut + 1:]
    a.out = os.path.abspath(a.out)
    os.makedirs(a.out, exist_ok=True)
    a.figures = a.figures or make_figures(os.path.join(a.out, "figures"))
    only = {int(x) for x in a.only.split(",")} if a.only else None

    signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))  # so the finally below stops the game
    results, cur = [], [None]
    try:
        run_steps(a, only, results, cur)
    finally:
        if cur[0]:
            cur[0].close()
    print(f"\n{'step':<26} result  time   AVs")
    for r in results:
        print(f"{r['step']:>2} {r['name']:<23} {r['result']:<6} {r['seconds']:>4}s {r['avs']:>6}")
    fails = sum(r["result"] == "FAIL" for r in results)
    print(f"{'FAIL' if fails else 'PASS'}: {fails} of {len(results)} steps failed; {a.out}")
    sys.exit(1 if fails else 0)



def run_steps(a, only, results, cur):
    """Runs the steps; cur[0] holds the open Session, so main can close it on any exit."""
    recoveries, s = 0, None
    for n, (name, fn, game) in enumerate(STEPS, 1):
        if only and n not in only:
            continue
        r = {"step": n, "name": name, "result": "PASS", "detail": "", "seconds": 0, "avs": 0}
        t0 = time.time()
        try:
            if game == "fresh" and s:
                s.close()
                s = cur[0] = None
            if s is None:
                if game == "title":
                    s = cur[0] = Session(a, "main", common.front_end_rom())
                else:
                    recoveries += 1
                    r["detail"] = f"(recovery game {recoveries}) "
                    s = recover(a, recoveries, cur)
            av0 = s.h.avs
            r["detail"] += fn(s)
            s.shot(f"{n:02d}_{fn.__name__[5:]}")
            r["avs"] = s.h.avs - av0
        except Exception as e:  # noqa: BLE001 - every failure is a FAIL row, the run goes on
            r["result"], r["detail"] = "FAIL", r["detail"] + f"{type(e).__name__}: {e}"
            s = cur[0]
            if s:
                r["avs"] = s.h.avs
                r["log"] = s.h.dump(s.dir, f"{n:02d}_fail")
                # A hang needs a new game; so does a front-end step, which left the game somewhere unknown.
                keep = game != "title" and fn is not step_pick and not isinstance(e, health.Unhealthy)
                try:
                    if keep:
                        s.to_play()
                        s.h.poll()
                except Exception:  # noqa: BLE001
                    keep = False
                if not keep:
                    s.close()
                    s = cur[0] = None
        r["seconds"] = round(time.time() - t0)
        results.append(r)
        print(f"{n:>2} {r['result']:4} {r['seconds']:>4}s AV {r['avs']:>6}  {name}: {r['detail']}", flush=True)
        json.dump(results, open(os.path.join(a.out, "results.json"), "w"), indent=1)


def selftest():
    # speed(): 2 units per game second along a line, whatever the sample spacing.
    assert abs(speed([(t, (2 * t, 0, 0)) for t in (0, 0.1, 0.35, 0.5, 1.0)]) - 2) < 1e-9
    assert speed([(1.0, (0, 0, 0))]) == 0.0
    print("ok")


if __name__ == "__main__":
    selftest() if sys.argv[1:] == ["--selftest"] else main()
