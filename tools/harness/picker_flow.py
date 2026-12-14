# picker_game.py script: portal prompt -> Start -> "Choose a Skylander" -> pick -> gameplay -> Start -> "Swap Skylander" -> pick.
# PICKER_FLOW=full|back|absent|hitch (absent: only checks the pause items; hitch: after the pick, opens and
# closes the pause menu 5 times in gameplay and reports the worst frame after each Start; run it with --timing).
# Shots and result.txt go to out/picker/<run>/.
import glob, re
flow = os.environ.get("PICKER_FLOW", "full")
T_START = time.time()
FRAMES = os.path.join(out, "frametimes.txt")
if flow == "hitch":
    extra = [*extra, f"--harness_frametimes={FRAMES}"]
g = boot(run, extra, 560 if os.environ.get("PICKER_SWAP2") or flow == "level" else 420, figures=os.environ.get("PICKER_FIGURES"))
m = Mem(g)
res = []
OURS = ("Choose a Skylander", "Swap Skylander")


def say(s):
    print(s, flush=True)
    res.append(s)


def refs():
    logs = sorted(glob.glob(os.path.join(ROOT, "out/build/rel/logs/*.log")), key=os.path.getmtime)
    for line in open(logs[-1], errors="replace") if logs else []:
        r = re.search(r"game_ui: menu control data (\w+) -> (\w+)", line)
        if r:
            return int(r[1], 16), int(r[2], 16)
    return 0, 0


ref, root = 0, 0


def page():
    d = m.path(root, ["current menu", "menu def"])
    return m.text(m.path(d, ["title"])), [m.text(m.path(o, ["title"])) for o in m.set_items(m.member(d, "menu options"))]


def focus():
    return m.text(m.path(root, ["input scratch", "selection cur", "item def", "title"]))


def portal():
    # "portal control data" sits 0x83B0 after "menu control data" in global.bld (UI1 probe: B8183934 - B817B584).
    p = m.target(ref + 0x83B0)
    st = m.path(p, ["portal manager", "current state"]) or m.target(m.member(m.path(p, ["portal manager"]), "current state name"))
    pause = m.member(p, "portal pause state")
    return f"pause state {m.u(pause + 0x20) if pause else '?'} state '{m.name(st) or m.text(st)}'"


def press(b, wait=2.0):
    g.cmd(f"input {b} 6")
    time.sleep(wait)


def to_ours():
    for _ in range(8):
        if focus() in OURS:
            return True
        press("right", 1.0)
    return focus() in OURS


def pick(n_right):
    for _ in range(n_right):
        press("right", 1.0)
    f = focus()
    press("a", 3)
    return f


t0 = time.time()
while time.time() - t0 < 220:
    time.sleep(2)
    ref, root = refs()
    if root and m.name(m.path(root, ["current menu", "menu def", "title"])) == "PortalPrompt_AtoJoin":
        break
say(f"{time.time() - t0:.0f}s prompt: {m.name(m.path(root, ['current menu', 'menu def', 'title']))} | {portal()}")
time.sleep(4)
png(g, out, "0_prompt")
press("start", 3)
say(f"start: page {page()} focus '{focus()}'")
png(g, out, "1_pause")
if flow == "absent":
    say(f"ours present: {any(t in OURS for t in page()[1])}")
else:
    say(f"to ours: {to_ours()} focus '{focus()}'")
    png(g, out, "2_pause_ours")
    press("a", 3)
    say(f"after A: page {page()} focus '{focus()}'")
    png(g, out, "3_picker")
    if os.environ.get("PICKER_DUMP"):
        exec(open(os.path.join(ROOT, "tools/harness/picker_probe.py")).read().split("t0 = time.time()")[0].split("m = Mem(g)")[1])
        lines = []
        dump(m.path(root, ["current menu", "menu def"]), 8, "", lines, set())
        open(os.path.join(out, "picker.txt"), "w").write("\n".join(lines) + "\n")
    if flow == "back":
        press("b", 3)
        say(f"after B: page {page()} focus '{focus()}'")
        png(g, out, "4_after_back")
    else:
        say(f"picked '{pick(1)}'")
        say(f"after pick: page {page()} | {portal()}")
        png(g, out, "4_after_pick")
        time.sleep(15)
        say(f"+15s: page {page()[0]} | {portal()}")
        png(g, out, "5_reveal")
        time.sleep(15)
        g.cmd("input lx=0.0,ly=1.0 60")
        time.sleep(3)
        say(f"+33s: page {page()[0]} | {portal()}")
        png(g, out, "6_gameplay")
        if flow == "level":
            # Level change: Game Paused > Chapter Select, then PICKER_LEVEL_KEYS (comma list), then pick and swap there.
            press("start", 3)
            for _ in range(8):
                if focus() == "Chapter Select":
                    break
                press("left", 1.0)
            press("a", 3)
            say(f"chapter select: page {page()} focus '{focus()}'")
            png(g, out, "7_chapters")
            for i, k in enumerate(filter(None, os.environ.get("PICKER_LEVEL_KEYS", "").split(","))):
                press(k, 2.5)
                say(f"key {k}: status {g.cmd('status')}")
                say(f"key {k}: page {page()} focus '{focus()}'")
                png(g, out, f"8_key{i}")
            t1 = time.time()
            time.sleep(20)  # the old level is still "In Game" until the load starts
            while time.time() - t1 < 150 and "In Game" not in portal():
                say(f"loading: frame {g.cmd('status')['frame']}")
                time.sleep(5)
            time.sleep(8)
            say(f"new level after {time.time() - t1:.0f}s: page {page()[0]} | {portal()}")
            png(g, out, "9_new_level")
            for n, (shot, right) in enumerate([("10_picker", 2), ("12_picker_swap", 1)]):
                press("start", 3)
                say(f"to ours: {to_ours()} focus '{focus()}'")
                press("a", 3)
                say(f"after A: page {page()} focus '{focus()}'")
                png(g, out, shot)
                say(f"picked '{pick(right)}'")
                time.sleep(25)
                g.cmd("input lx=0.0,ly=1.0 60")
                time.sleep(3)
                say(f"+28s: page {page()[0]} | {portal()}")
                png(g, out, f"{11 + 2 * n}_played")
        elif flow == "hitch":
            presses = []
            for i in range(5):
                presses.append(g.cmd("status")["frame"])
                press("start", 3)
                say(f"pause {i}: page {page()[0]} items {page()[1]}")
                press("b", 3)
            png(g, out, "7_after_pauses")
            g.close()
            stamps = [int(x) for x in open(FRAMES)]  # host ns at each guest frame
            ft = [(b - a) / 1e6 for a, b in zip(stamps, stamps[1:])]
            base = sorted(ft[presses[0] - 600:presses[0]])
            say(f"gameplay before pauses: p50 {base[len(base) // 2]:.1f} ms, worst {base[-1]:.1f} ms")
            for i, f in enumerate(presses):
                say(f"pause {i} (frame {f}): worst frame in the 120 after Start {max(ft[f - 1:f + 120]):.1f} ms")
        if flow == "full":
            press("start", 3)
            say(f"start in game: page {page()} focus '{focus()}'")
            say(f"to ours: {to_ours()} focus '{focus()}'")
            png(g, out, "7_pause_swap")
            press("a", 3)
            say(f"after A: page {page()} focus '{focus()}'")
            png(g, out, "8_picker_swap")
            say(f"picked '{pick(3)}'")
            say(f"after pick: page {page()} | {portal()}")
            time.sleep(12)
            png(g, out, "9_after_swap")
            time.sleep(12)
            g.cmd("input lx=0.0,ly=1.0 60")
            time.sleep(3)
            say(f"+27s: page {page()[0]} | {portal()}")
            png(g, out, "10_swapped")
            if os.environ.get("PICKER_SWAP2"):
                press("start", 3)
                say(f"to ours: {to_ours()} focus '{focus()}'")
                press("a", 3)
                say(f"after A: page {page()} focus '{focus()}'")
                png(g, out, "11_picker_swap2")
                for _ in range(6):
                    if focus() == "Legendary Bash":
                        break
                    press("right", 1.0)
                say(f"picked '{pick(0)}'")
                time.sleep(24)
                g.cmd("input lx=0.0,ly=1.0 60")
                time.sleep(3)
                say(f"+27s: page {page()[0]} | {portal()}")
                png(g, out, "12_swapped2")
                press("start", 3)
                say(f"to ours: {to_ours()} focus '{focus()}'")
                press("a", 3)
                png(g, out, "13_picker_swap3")
                press("b", 2)
                press("b", 2)
av = 0
for f in glob.glob(os.path.join(ROOT, "out/build/rel/logs/*.log")):
    if os.path.getmtime(f) < T_START:
        continue
    for line in open(f, errors="replace"):
        if "access violation" in line.lower():
            av += 1
        elif "portal picker" in line or "Portal:" in line:
            res.append("log: " + line.strip()[-200:])
res.append(f"access violations: {av}")
print(res[-1])
open(os.path.join(out, "result.txt"), "w").write("\n".join(res) + "\n")
g.close()
