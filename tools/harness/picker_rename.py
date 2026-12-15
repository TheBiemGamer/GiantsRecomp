# picker_game.py script for Rename on a fresh install. Player 1 creates Hot Dog; A on the grid's centre card
# opens its actions, and Rename opens the game's nickname keyboard: the old name is deleted, "spark" typed,
# and Done saves it to the figure file and returns to play. Then Y on the figure in its carousel opens the
# figure page, whose Rename saves "ember". Then RB chooses player 2, whose Spyro joins, and player 2's card
# renames it to "zap". Last, START on the keyboard shows a pause menu without Skylanders, and B (then Yes) on the
# keyboard returns to play. Each step prints CHECK PASS or CHECK FAIL. Shots, dumps and result.txt go to
# out/picker/<run>/ (PICKER_OUT_DIR overrides). Set PICKER_EXIT=800.
import subprocess
exec(open(os.path.join(ROOT, "tools/harness/picker_fresh.py")).read().split("\nt0 = time.time()\n")[0])


def nick(name):
    """The nickname saved in the figure file whose name contains name."""
    fs = [f for f in glob.glob(os.path.join(UD, "figures", "**", "*.dump"), recursive=True) if name in os.path.basename(f)]
    r = subprocess.run(["python3", os.path.join(ROOT, "tools/harness/figure_nick.py"), *fs], capture_output=True, text=True)
    say(f"nickname of {name}: {r.stdout.strip() or r.stderr.strip()}")
    return r.stdout


def key(ch, pad):
    """Moves to the letter key ch and presses A. Rows a-j, k-s, t-z; the last row starts with Shift, so its
    letters sit one column to the right. Moves along the row first: up and down keep the column."""
    rows = [("abcdefghij", 0), ("klmnopqrs", 0), ("tuvwxyz", 1)]

    def cell(c):
        return next(((r, row.index(c) + off) for r, (row, off) in enumerate(rows) if len(c) == 1 and c in row), None)

    want = cell(ch)
    for _ in range(25):
        f = focus().lower()
        at = cell(f)
        if at == want:
            g.cmd(f"{pad} a 6")
            time.sleep(1.0)
            return True
        if not at:
            k = "down" if f.startswith("done") else "up"
        else:
            k = "right" if at[1] < want[1] else "left" if at[1] > want[1] else "down" if at[0] < want[0] else "up"
        g.cmd(f"{pad} {k} 6")
        time.sleep(0.6)
    say(f"key {ch!r} not reached, focus {focus()!r}")
    return False


def type_name(word, what, pad="input"):
    """On the shown nickname keyboard: deletes the old name, types word, presses Done; True when play resumes."""
    took = wait_page("NICKNAME", 20)
    check(f"{what}: the nickname keyboard shows ({took:.1f}s)", took >= 0)
    if took < 0:
        return False
    time.sleep(1)
    shot(f"keyboard_{word}")
    # The keyboard takes the pad of the figure's player; Done! is above the letters, space below them.
    for p in ([pad, "input2"] if pad == "input" else [pad]):
        before = focus()
        for k in ("down", "up"):
            g.cmd(f"{p} {k} 6")
            time.sleep(0.6)
            if focus() != before:
                break
        if focus() != before:
            pad = p
            break
    say(f"{what}: {pad} drives the keyboard")
    for _ in range(12):
        g.cmd(f"{pad} y 6")
        time.sleep(0.5)
    check(f"{what}: typed {word!r}", all(key(c, pad) for c in word))
    shot(f"typed_{word}")
    # Done! sits above h-j only: up to the top row, right to h, then up.
    for _ in range(14):
        f = focus().lower()
        if f.startswith("done"):
            break
        at = next((r for r, row in enumerate(["abcdefghij", "klmnopqrs", "tuvwxyz"]) if len(f) == 1 and f in row), 0)
        k = "right" if at == 0 and len(f) == 1 and f in "abcdefg" else "up"
        g.cmd(f"{pad} {k} 6")
        time.sleep(0.6)
    check(f"{what}: focus on Done ({focus()!r})", focus().startswith("Done"))
    g.cmd(f"{pad} a 6")
    return wait_play(10)


t0 = time.time()
while time.time() - t0 < 220:
    time.sleep(2)
    ref, root = refs()
    if root and where() in ("PortalPrompt_AtoJoin", "Sky2CollectionMenu_Title"):
        break
state(f"{time.time() - t0:.0f}s prompt")
check("the prompt opens the grid", wait_page("Sky2CollectionMenu_Title", 10) >= 0)
time.sleep(2)
create_in("Fire", "Collection_MinionIcon_105")
time.sleep(8)
# 1. Player 1: centre card > Rename.
open_library()
card("On the portal")
press("a", 3)
shot("actions_p1")
check(f"A on player 1's card opens its actions ({options()})", options()[:1] == ["Rename"])
seek(text_starts("Rename"), keys=("left",), n=3)
press("a", 1)
check("Done on the keyboard resumes play", type_name("spark", "card Rename"))
time.sleep(4)
check("the file has the nickname spark", "'spark'" in nick("Hot Dog"))
# 2. Player 1: Y on the figure in its carousel > Rename.
open_library()
card_in(GRID, "Fire")
press("a", 3)
time.sleep(1)
shot("carousel_spark")
press("y", 1)
for _ in range(24):
    if options()[:1] == ["Rename"]:
        break
    time.sleep(0.25)
time.sleep(1)
check(f"Y on the figure opens its page ({page()[0]!r}, {options()})", options()[:2] == ["Rename", "Delete"])
shot("figure_page")
seek(text_starts("Rename"), keys=("left",), n=3)
press("a", 1)
check("Done on the keyboard resumes play", type_name("ember", "figure page Rename"))
time.sleep(4)
check("the file has the nickname ember", "'ember'" in nick("Hot Dog"))
# 3. Player 2: RB > create Spyro > join > player 2's card > Rename.
open_library()
press("rb", 2)
create_in("Magic", "Collection_MinionIcon_016")
time.sleep(4)
g.cmd("input2 a 6")
time.sleep(8)
open_library()
press("rb", 2)
check(f"player 2's card shows Spyro ({card_text()!r})", card_text() == "P2 Spyro")
card("On the portal")
press("a", 3)
shot("actions_p2")
check(f"A on player 2's card opens its actions ({options()})", options()[:1] == ["Rename"])
seek(text_starts("Rename"), keys=("left",), n=3)
press("a", 1)
check("Done on the keyboard resumes play", type_name("zap", "player 2 Rename"))
time.sleep(4)
check("the file has the nickname zap", "'zap'" in nick("Spyro"))
# 4. START on the keyboard: the pause menu has no Skylanders item; B there and B on the keyboard return to play.
open_library()
card("On the portal")
press("a", 3)
seek(text_starts("Rename"), keys=("left",), n=3)
press("a", 1)
wait_page("NICKNAME", 20)
time.sleep(1)
press("start", 3)
shot("pause_over_keyboard")
check(f"the pause menu over the keyboard has no Skylanders ({page()[1]})",
      where() == "Game Paused" and "Skylanders" not in page()[1])
press("b", 3)
if wait_page("NICKNAME", 3) < 0:
    press("start", 3)
press("b", 2)
# The game asks first: "Changes will be lost. Are you sure...?"
if where() == "UI_Keyboard_Backout":
    shot("keyboard_backout")
    seek(text_starts("Yes"), keys=("left", "right", "up", "down"), n=2)
    press("a", 2)
check("B on the keyboard (and Yes) returns to play", wait_play(10))
time.sleep(4)
check("Hot Dog keeps the nickname ember", "'ember'" in nick("Hot Dog"))
av = 0
for f in glob.glob(os.path.join(ROOT, "out/build/rel/logs/*.log")):
    if os.path.getmtime(f) < T_START:
        continue
    for line in open(f, errors="replace"):
        if "access violation" in line.lower():
            av += 1
        elif "portal picker: rename" in line:
            res.append("log: " + line.strip()[-260:])
check(f"no access violations ({av})", av == 0)
open(os.path.join(out, "result.txt"), "w").write("\n".join(res) + "\n")
g.close()
