# picker_game.py script for a fresh install (empty figures folder), played as a player: portal prompt >
# START > Create a Skylander > Fire > Hot Dog > A puts Hot Dog on the portal; B (back to the pause menu)
# resumes play with it. Then Create > Life > Tree Rex replaces it, Choose > Fire > Hot Dog picks it back, B steps back
# one page at a time, START from a carousel closes the menus, and player 2 creates Spyro. Shots of each
# step and of the grid's centre card with 0, 1 and 2 figures. Shots, dumps and result.txt go to
# out/picker/<run>/ (PICKER_OUT_DIR overrides).
import glob, re, struct
exec(open(os.path.join(ROOT, "tools/harness/picker_create.py")).read().split("\nt0 = time.time()\n")[0])
IN_PLAY = ("< Join Game", "")


def where():
    return m.name(m.path(root, ["current menu", "menu def", "title"])) or page()[0]


def check(what, ok):
    say(f"CHECK {'PASS' if ok else 'FAIL'}: {what} (menu '{where()}' page '{page()[0]}')")


def in_play():
    return page()[0] in IN_PLAY and where() not in ("Game Paused", "Sky2CollectionMenu_Title", "Sky2CollectionMenu_TitleAll")


def centre(name):
    it = next((o for o in m.set_items(m.member(m.path(root, ["current menu", "menu def"]), "menu options"))
               if m.name(m.path(o, ["title"])) != "" and "UI_ElementName" not in m.name(m.path(o, ["title"]))), 0)
    lines = [f"centre card {it:08X} text {m.text(m.path(it, ['title']))!r}"]
    for e in m.set_items(m.member(it, "extra def data")):
        for mm in m.members(e):
            lines.append(f"  {m.name(mm)!r} vt {m.u(mm):08X} +20 {m.u(mm + 0x20):08X} -> {m.name(m.target(mm))!r}")
    res.extend(lines)
    open(os.path.join(out, f"centre_{name}.txt"), "w").write("\n".join(lines) + "\n")
    say(lines[0])


def open_library():
    """The pause item reads "Choose a Skylander" at the prompt and "Skylanders" in play."""
    if where() != "Game Paused":
        press("start", 3)
    seek(lambda: focus() in OURS, "input", ("left", "right"), 8)
    say(f"pause focus '{focus()}'")
    press("a", 2)
    wait_page("Sky2CollectionMenu_Title")
    time.sleep(2)


def back_to_play():
    for _ in range(4):
        if where() == "Game Paused":
            press("start", 4)
            return
        press("b", 3)


def create_and_play(element, image, pad="input"):
    card_in(CREATE_GRID, element, pad) if pad == "input" else None
    g.cmd(f"{pad} a 6")
    time.sleep(4)
    state(f"create {element} carousel")
    shot(f"create_{element.lower()}")
    seek(image_is(image), pad, ("right", "left"), 8)
    state(f"focus {image}")
    shot(f"create_{element.lower()}_focus")
    g.cmd(f"{pad} a 6")
    time.sleep(4)
    state(f"A on {image}")
    shot(f"after_create_{element.lower()}")
    g.cmd(f"{pad} b 6")
    time.sleep(5)
    state(f"B after creating {image}")
    shot(f"play_after_create_{element.lower()}")
    check(f"create {image} and B land in play", in_play())


t0 = time.time()
while time.time() - t0 < 220:
    time.sleep(2)
    ref, root = refs()
    if root and m.name(m.path(root, ["current menu", "menu def", "title"])) == "PortalPrompt_AtoJoin":
        break
state(f"{time.time() - t0:.0f}s prompt")
res.extend("file before: " + f for f in files())
shot("prompt")
time.sleep(3)
press("start", 3)
state("START at the prompt")
shot("pause_at_prompt")
check("pause menu lists Create a Skylander", "Create a Skylander" in page()[1])
check("pause menu lists Choose a Skylander", "Choose a Skylander" in page()[1])
# The library with nothing in it: the grid opens, its centre card says the portal is empty.
open_item("Choose a Skylander")
shot("grid_empty")
centre("empty")
press("b", 4)
state("B on the empty grid")
check("B on the grid goes back to the pause menu", where() == "Game Paused")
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
# START from a carousel: does it close everything?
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
card("Fire")
press("a", 4)
seek(image_is("Collection_MinionIcon_105"), "input", ("right", "left"), 6)
state("focus Hot Dog")
shot("choose_hot_dog")
press("a", 4)
state("A on Hot Dog")
shot("after_choose")
press("b", 5)
check("choose and B land in play", in_play())
time.sleep(10)
shot("play_hot_dog")
# Player 2 joins and creates Spyro; the grid then names both.
g.cmd("input2 a 6")
time.sleep(5)
state("P2 joined")
shot("p2_prompt")
g.cmd("input2 start 6")
time.sleep(3)
seek(lambda: focus() == "Create a Skylander", "input2", ("right", "left"), 8)
g.cmd("input2 a 6")
wait_page("Sky2CollectionMenu_Title")
time.sleep(2)
card_in(CREATE_GRID, "Magic", "input2")
create_and_play("Magic", "Collection_MinionIcon_016", "input2")
time.sleep(10)
shot("play_p2")
open_library()
shot("grid_two")
centre("two")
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
