# picker_game.py script for Rename (FIG3b): Eruptor on P1 and play; its slot page's Rename opens the game's
# own nickname keyboard; the old name is deleted and "Spark" typed; Done saves it to the figure file. Then
# the figure is taken off and put back, and Back shows the name in the game's Skylander Info.
# Shots, dumps and result.txt go to out/picker/<run>/ (PICKER_OUT_DIR overrides).
import glob, subprocess
exec(open(os.path.join(ROOT, "tools/harness/picker_manage.py")).read().split("\nt0 = time.time()\n")[0])


def cur():
    return m.name(m.path(root, ["current menu", "menu def", "title"]))


def nick(what):
    fs = sorted(glob.glob(os.path.join(UD, "figures", "**", "eruptor*.dump"), recursive=True))
    r = subprocess.run(["python3", os.path.join(ROOT, "tools/harness/figure_nick.py"), *fs], capture_output=True, text=True)
    say(f"{what}: {r.stdout.strip() or r.stderr.strip()}")


def key(ch):
    """Moves to the letter key ch on the keyboard (rows a-j, k-s, t-z) and presses A."""
    rows = ["abcdefghij", "klmnopqrs", "tuvwxyz"]
    want = next((r, row.index(ch)) for r, row in enumerate(rows) if ch in row)
    for _ in range(25):
        f = focus().lower()
        at = next(((r, row.index(f)) for r, row in enumerate(rows) if len(f) == 1 and f in row), None)
        if at == want:
            press("a", 1.0)
            return True
        k = "down" if not at or at[0] < want[0] else "up" if at[0] > want[0] else "right" if at[1] < want[1] else "left"
        g.cmd(f"input {k} 6")
        time.sleep(0.6)
    say(f"key {ch!r} not reached, focus {focus()!r}")
    return False


t0 = time.time()
while time.time() - t0 < 220:
    time.sleep(2)
    ref, root = refs()
    if root and cur() == "PortalPrompt_AtoJoin":
        break
state(f"{time.time() - t0:.0f}s prompt")
open_grid()
pick("Fire", "Collection_MinionIcon_009")
press("b", 4)
play(15)
nick("before")
open_portal_page()
slot_page("P1")
shot("slot_page")
dump("slot_page")
seek(text_starts("Rename"), keys=("right",), n=4)
state("focus Rename")
shot("slot_page_rename")
press("a", 2)
took = wait_page("NICKNAME", 20)
say(f"keyboard shown {took:.1f}s after A")
state("keyboard")
shot("keyboard")
if took < 0:
    open(os.path.join(out, "result.txt"), "w").write("\n".join(res) + "\n")
    g.close()
    raise SystemExit("no keyboard")
for _ in range(10):
    press("y", 0.6)
typed = all(key(c) for c in "spark")
say(f"typed all keys: {typed}")
state("typed")
shot("typed")
seek(text_starts("Done"), keys=("up", "right"), n=4)
state("focus Done")
shot("focus_done")
press("a", 4)
state("after Done")
shot("after_done")
time.sleep(4)
nick("after Done")
close_all()
play(10)
nick("after play")
open_portal_page()
shot("portal_page_after")
slot_page("P1")
seek(text_starts("Remove"), keys=("right", "left"), n=4)
press("a", 3)
close_all()
time.sleep(3)
open_grid()
pick("Fire", "Collection_MinionIcon_009")
press("b", 4)
play(12)
press("back", 6)
state("Skylander Info after re-place")
shot("info_after_replace")
press("b", 3)
close_all()
play(8)
shot("play_end")
nick("end")
av = 0
for f in glob.glob(os.path.join(ROOT, "out/build/rel/logs/*.log")):
    if os.path.getmtime(f) < T_START:
        continue
    for line in open(f, errors="replace"):
        if "access violation" in line.lower():
            av += 1
        elif "portal picker: rename" in line:
            res.append("log: " + line.strip()[-260:])
res.append(f"access violations: {av}")
print(res[-1])
open(os.path.join(out, "result.txt"), "w").write("\n".join(res) + "\n")
g.close()
