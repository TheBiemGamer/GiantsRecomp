# picker_game.py script for a fresh install (empty figures folder), played as a player. The prompt opens the
# empty library grid by itself; B shows the prompt again; START > Create a Skylander > Fire > Hot Dog > A puts
# Hot Dog on the portal and resumes play with no more presses. Then B steps back one page at a time, START on a
# carousel resumes play, Create > Life > Tree Rex replaces Hot Dog, Choose > Fire > Hot Dog picks it back, and
# player 2 creates Spyro, has it removed on its slot page and chooses Tree Rex at its prompt; the grid's centre
# card then names both. Shots of each step and of the centre card with 0, 1 and 2 figures. Shots, dumps and
# result.txt go to out/picker/<run>/ (PICKER_OUT_DIR overrides).
import glob, re, struct
exec(open(os.path.join(ROOT, "tools/harness/picker_create.py")).read().split("\nt0 = time.time()\n")[0])
IN_PLAY = ("< Join Game", "")


def where():
    return m.name(m.path(root, ["current menu", "menu def", "title"])) or page()[0]


def check(what, ok):
    say(f"CHECK {'PASS' if ok else 'FAIL'}: {what} (menu '{where()}' page '{page()[0]}')")


def in_play():
    return page()[0] in IN_PLAY and where() not in ("Game Paused", "Sky2CollectionMenu_Title", "Sky2CollectionMenu_TitleAll")


def centre_item():
    return next((o for o in m.set_items(m.member(m.path(root, ["current menu", "menu def"]), "menu options"))
                 if m.name(m.path(o, ["title"])) != "" and "UI_ElementName" not in m.name(m.path(o, ["title"]))), 0)


def centre(name):
    it = centre_item()
    lines = [f"centre card {it:08X} text {m.text(m.path(it, ['title']))!r}"]
    for e in m.set_items(m.member(it, "extra def data")):
        for mm in m.members(e):
            lines.append(f"  {m.name(mm)!r} vt {m.u(mm):08X} +20 {m.u(mm + 0x20):08X} -> {m.name(m.target(mm))!r}")
    res.extend(lines)
    open(os.path.join(out, f"centre_{name}.txt"), "w").write("\n".join(lines) + "\n")
    say(lines[0])


def open_library(pad="input"):
    """The pause item reads "Choose a Skylander" at the prompt and "Skylanders" in play."""
    for _ in range(2):
        if where() != "Game Paused":
            g.cmd(f"{pad} start 6")
            time.sleep(3)
        seek(lambda: focus() in OURS, pad, ("left", "right"), 8)
        say(f"pause focus '{focus()}'")
        g.cmd(f"{pad} a 6")
        if wait_page("Sky2CollectionMenu_Title") >= 0:
            break
    time.sleep(2)


def back_to_play():
    for _ in range(4):
        if in_play():
            return
        if where() == "Game Paused":
            press("start", 4)
            return
        press("b", 3)


def wait_play(secs=8):
    for _ in range(int(secs / 0.25)):
        if in_play():
            return True
        time.sleep(0.25)
    return in_play()


def create_and_play(element, image, pad="input"):
    card_in(CREATE_GRID, element, pad)
    g.cmd(f"{pad} a 6")
    time.sleep(4)
    state(f"create {element} carousel")
    shot(f"create_{element.lower()}")
    seek(image_is(image), pad, ("right", "left"), 8)
    state(f"focus {image}")
    shot(f"create_{element.lower()}_focus")
    g.cmd(f"{pad} a 6")
    check(f"A on {image} creates it and lands in play", wait_play())
    shot(f"play_after_create_{element.lower()}")


def choose_and_play(element, image, pad="input"):
    card_in(GRID, element, pad)
    g.cmd(f"{pad} a 6")
    time.sleep(4)
    seek(image_is(image), pad, ("right", "left"), 6)
    state(f"focus {image}")
    shot(f"choose_{element.lower()}_focus")
    g.cmd(f"{pad} a 6")
    check(f"A on {image} picks it and lands in play", wait_play())
    shot(f"play_after_choose_{element.lower()}")


t0 = time.time()
while time.time() - t0 < 220:
    time.sleep(2)
    ref, root = refs()
    if root and where() in ("PortalPrompt_AtoJoin", "Sky2CollectionMenu_Title"):
        break
state(f"{time.time() - t0:.0f}s prompt")
res.extend("file before: " + f for f in files())
# The prompt opens the library by itself; with nothing in it the centre card says the portal is empty.
check("the prompt opens the library grid", wait_page("Sky2CollectionMenu_Title", 10) >= 0)
time.sleep(2)
shot("grid_empty")
centre("empty")
press("b", 4)
state("B on the empty grid")
check("B on the grid shows the prompt", where() == "PortalPrompt_AtoJoin")
press("start", 3)
state("START at the prompt")
shot("pause_at_prompt")
check("pause menu lists Create a Skylander", "Create a Skylander" in page()[1])
check("pause menu lists Choose a Skylander", "Choose a Skylander" in page()[1])
# The player's flow: Create > Fire > Hot Dog > A, and play.
open_item("Create a Skylander")
shot("create_grid")
create_and_play("Fire", "Collection_MinionIcon_105")
res.extend("file after create: " + f for f in files())
for i in range(3):
    time.sleep(8)
    g.cmd("input lx=0.0,ly=1.0 60")
    time.sleep(2)
    state(f"play {10 * (i + 1)}s")
    shot(f"play_{10 * (i + 1)}s")
# The centre card with one figure.
open_library()
shot("grid_one")
centre("one")
# B steps back one page: carousel > grid > pause menu; START closes the pause menu.
card("Fire")
press("a", 4)
state("Fire carousel")
shot("carousel_fire")
press("b", 4)
check("B on a carousel goes back to the grid", where() == "Sky2CollectionMenu_Title")
press("b", 4)
check("B on the grid goes back to the pause menu", where() == "Game Paused")
press("start", 4)
check("START on the pause menu resumes play", in_play())
# START on a carousel closes every menu.
open_library()
card("Fire")
press("a", 4)
press("start", 5)
state("START on a carousel")
shot("start_on_carousel")
check("START on a carousel resumes play", in_play())
back_to_play()
# Create replaces player 1's figure; Choose picks the first one back.
open_item("Create a Skylander")
create_and_play("Life", "Collection_MinionIcon_112")
time.sleep(10)
shot("play_tree_rex")
open_library()
choose_and_play("Fire", "Collection_MinionIcon_105")
time.sleep(10)
shot("play_hot_dog")
# Player 2 joins, creates Spyro, then chooses Tree Rex; the grid then names both.
g.cmd("input2 a 6")
time.sleep(5)
state("P2 joined")
shot("p2_prompt")
p2_auto = wait_page("Sky2CollectionMenu_Title", 6) >= 0
say(f"P2 prompt opened the library by itself: {p2_auto}")
if p2_auto:
    shot("p2_auto_grid")
    g.cmd("input2 b 6")
    time.sleep(3)
g.cmd("input2 start 6")
time.sleep(3)
seek(lambda: focus() == "Create a Skylander", "input2", ("right", "left"), 8)
g.cmd("input2 a 6")
wait_page("Sky2CollectionMenu_Title")
time.sleep(2)
create_and_play("Magic", "Collection_MinionIcon_016", "input2")
time.sleep(10)
shot("play_p2_spyro")
# In play the library swaps player 1's figure; player 2 chooses at its own prompt, so its figure comes off first.
open_library()
card("On the portal")
press("a", 3)
seek(text_starts("P2"), keys=("right",), n=4)
press("a", 3)
state("P2 slot page")
press("a", 3)  # Remove is first and focused
time.sleep(5)
state("removed P2")
shot("p2_removed")
back_to_play()
open_library("input2")
choose_and_play("Life", "Collection_MinionIcon_112", "input2")
time.sleep(10)
shot("play_p2_tree_rex")
open_library()
shot("grid_two")
centre("two")
check("centre card names both players", m.text(m.path(centre_item(), ["title"])) == "Hot Dog\nP2: Tree Rex")
press("start", 5)
check("START on the grid resumes play", in_play())
back_to_play()
res.extend("file at the end: " + f for f in files())
av = 0
for f in glob.glob(os.path.join(ROOT, "out/build/rel/logs/*.log")):
    if os.path.getmtime(f) < T_START:
        continue
    for line in open(f, errors="replace"):
        if "access violation" in line.lower():
            av += 1
        elif "portal picker" in line and ("placed" in line or "created" in line or "centre" in line or "WARN" in line.upper()):
            res.append("log: " + line.strip()[-260:])
res.append(f"access violations: {av}")
print(res[-1])
open(os.path.join(out, "result.txt"), "w").write("\n".join(res) + "\n")
g.close()
