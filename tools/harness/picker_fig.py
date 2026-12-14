# picker_game.py script for the figure library (FIG1): pick at the prompt, library with the portal section,
# player 2 joins on pad 2 and picks, swap and remove player 2's figure. Needs nothing extra: adds --harness_pad2.
# PICKER_FLOW=fig (default) | back | battle (boot a battle level with PICKER_ROM; the pads in PICKER_PADS pick,
# default input,input2; with --portal_figure use PICKER_PADS=input2). Shots and result.txt go to out/picker/<run>/.
import glob, re
os.environ.setdefault("PICKER_FLOW", "fig")
exec(open(os.path.join(ROOT, "tools/harness/picker_flow.py")).read().split("t0 = time.time()")[0].replace(
    "g = boot(run, extra,", "g = boot(run, [*extra, '--harness_pad2'],").replace("420", "540"))
OURS = ("Choose a Skylander", "Skylanders")
step = [0]


def shot(name):
    step[0] += 1
    png(g, out, f"{step[0]:02d}_{name}")


def state(what):
    say(f"{what}: page {page()} focus '{focus()}' | {portal()}")


def go_to(name, n=10, pad="input"):
    for _ in range(n):
        if focus() == name:
            return True
        g.cmd(f"{pad} right 6")
        time.sleep(1.0)
    return focus() == name


def pjdump(name):
    # "player joined data" is an array object (vtable 820DF8A0); its layout is unknown, so dump the raw words.
    a = m.member(m.target(ref + 0x83B0), "player joined data")
    words = [m.u(a + 4 * k) for k in range(12)]
    lines = [f"{a:08X} raw " + " ".join(f"{w:08X}" for w in words)]
    for k, w in enumerate(words):
        if 0x40000000 <= w < 0xC0000000 and k > 1:
            sub = [m.u(w + 4 * j) for j in range(12)]
            lines.append(f"+{4*k:02X} {w:08X} -> " + " ".join(f"{x:08X}" for x in sub))
            for j, x in enumerate(sub[:6]):
                if 0x40000000 <= x < 0xC0000000:
                    lines.append(f"   [{j}] {x:08X} vt {m.u(x):08X} name '{m.name(x)}' -> " + " ".join(f"{m.u(x + 4 * i):08X}" for i in range(10)))
    open(os.path.join(out, name), "w").write("\n".join(lines) + "\n")
    return lines


def open_library():
    press("start", 3)
    ok = go_to("Choose a Skylander") if focus() == "Choose a Skylander" else go_to("Skylanders")
    press("a", 3)
    return ok


def play(secs=25):
    time.sleep(secs)
    g.cmd("input lx=0.0,ly=1.0 60")
    time.sleep(3)


if os.environ["PICKER_FLOW"] == "battle":
    t0 = time.time()
    while time.time() - t0 < 120 and not refs()[1]:
        time.sleep(2)
    ref, root = refs()
    time.sleep(70)
    state("battle level")
    shot("battle_start")
    if os.environ.get("PICKER_P1_ACCEPT"):  # the battle figure screen: player 1 keeps the --portal_figure Skylander
        g.cmd("input a 6")
        time.sleep(8)
        state("P1 accepted")
        shot("battle_p1_accepted")
    for pad in os.environ.get("PICKER_PADS", "input,input2").split(","):
        g.cmd(f"{pad} start 6")
        time.sleep(3)
        state(f"{pad} start")
        shot(f"battle_pause_{pad}")
        if page()[0] != "Game Paused":
            g.cmd(f"{pad} a 6")
            time.sleep(3)
            state(f"{pad} a")
            g.cmd(f"{pad} start 6")
            time.sleep(3)
            state(f"{pad} start again")
        go_to("Choose a Skylander", pad=pad)
        g.cmd(f"{pad} a 6")
        time.sleep(3)
        state(f"{pad} library")
        shot(f"battle_library_{pad}")
        go_to("Eruptor" if pad == "input" else "Spyro", pad=pad)
        g.cmd(f"{pad} a 6")
        time.sleep(12)
        state(f"{pad} picked")
        shot(f"battle_picked_{pad}")
    time.sleep(25)
    state("battle after both picks")
    shot("battle_play")
t0 = time.time()
while os.environ["PICKER_FLOW"] != "battle" and time.time() - t0 < 220:
    time.sleep(2)
    ref, root = refs()
    if root and m.name(m.path(root, ["current menu", "menu def", "title"])) == "PortalPrompt_AtoJoin":
        break
if os.environ["PICKER_FLOW"] != "battle":
    state(f"{time.time() - t0:.0f}s prompt")
    time.sleep(4)
    open_library()
    state("library at the prompt")
    shot("library_prompt")
if os.environ["PICKER_FLOW"] == "battle":
    pass
elif os.environ["PICKER_FLOW"] == "back":
    press("b", 3)
    state("after B")
    shot("after_back")
else:
    go_to("Eruptor")
    press("a", 3)
    state("picked Eruptor")
    play(30)
    state("play")
    shot("play_p1")
    open_library()
    state("library in play")
    shot("library_portal")
    press("right", 1.0)
    state("focus on a file")
    shot("library_files")
    press("b", 2)
    press("b", 3)
    # Player 2 joins on the second pad, then opens the pause menu at its prompt and picks.
    g.cmd("input2 a 6")
    time.sleep(5)
    state("P2 joined")
    shot("p2_prompt")
    g.cmd("input2 start 6")
    time.sleep(3)
    state("P2 start")
    shot("p2_pause")
    go_to("Choose a Skylander", pad="input2")
    g.cmd("input2 a 6")
    time.sleep(3)
    state("P2 library")
    shot("p2_library")
    go_to("Spyro", pad="input2")
    g.cmd("input2 a 6")
    time.sleep(3)
    state("P2 picked Spyro")
    play(30)
    state("play with P2")
    shot("play_p2")
    open_library()
    state("library with two players")
    shot("library_two")
    press("right", 1.0)
    state("focus P2 entry")
    press("a", 3)
    state("P2 slot page")
    shot("slot_page")
    go_to("Lightning Rod")
    press("a", 3)
    state("swapped P2 to Lightning Rod (back on the library)")
    shot("after_swap_library")
    press("b", 3)
    state("B after the swap")
    play(30)
    state("play after swap")
    shot("play_swapped")
    open_library()
    state("library after swap")
    shot("library_after_swap")
    press("right", 1.0)
    press("a", 3)
    state("P2 slot page again")
    shot("slot_page_again")
    press("a", 3)  # Remove is first and focused
    state("removed P2 (back on the library)")
    press("b", 3)
    time.sleep(8)
    state("B, +8s after remove")
    shot("after_remove")
    time.sleep(2)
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
