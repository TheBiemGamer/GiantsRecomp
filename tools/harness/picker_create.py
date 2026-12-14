# picker_game.py script for "Create a Skylander" (FIG2): at the prompt the pause item opens the game's
# element grid in the create mode; Fire > Hot Dog and Life > Tree Rex each make a new figure file; the
# library then lists them and places Hot Dog on player 1, who plays 30 s. Also shots the library's
# Fire carousel title, the Earth carousel (a Legendary file's name plate) and the portal page.
# Shots, dumps and result.txt go to out/picker/<run>/ (PICKER_OUT_DIR overrides, e.g. out/fig2).
import glob, re, struct
exec(open(os.path.join(ROOT, "tools/harness/picker_look.py")).read().split("\nt0 = time.time()\n")[0])
if os.environ.get("PICKER_OUT_DIR"):
    out = os.environ["PICKER_OUT_DIR"]
    os.makedirs(out, exist_ok=True)
CREATE_GRID = ["Life", "Earth", "Water", "Magic", "Create a Skylander", "Tech", "Fire", "Air", "Undead"]


def card_in(grid, name, pad="input"):
    for _ in range(6):
        cur = next((i for i, c in enumerate(grid) if focus().startswith(c)), -1)
        want = grid.index(name)
        if cur == want or cur < 0:
            break
        k = "down" if want // 3 > cur // 3 else "up" if want // 3 < cur // 3 else "right" if want > cur else "left"
        g.cmd(f"{pad} {k} 6")
        time.sleep(0.8)
    return focus().startswith(name)


def open_item(title):
    """A prompt opens the library grid by itself; B there shows the prompt, and START the pause menu."""
    if wait_page("Sky2CollectionMenu_Title", 4) >= 0:
        if title == "Choose a Skylander":
            say("grid opened by the prompt")
            time.sleep(2)
            return
        press("b", 3)
    for _ in range(2):
        if m.name(m.path(root, ["current menu", "menu def", "title"])) != "Game Paused":
            g.cmd("input start 6")
            time.sleep(3)
        seek(lambda: focus() == title, "input", ("right", "left") if title.startswith("Create") else ("left", "right"), 8)
        say(f"pause focus '{focus()}'")
        g.cmd("input a 6")
        if (took := wait_page("Sky2CollectionMenu_Title")) >= 0:
            break
    time.sleep(2)
    say(f"grid shown {took:.1f}s after A on {title}")


def create(element, image):
    card_in(CREATE_GRID, element)
    press("a", 4)
    state(f"create {element} carousel")
    shot(f"create_{element.lower()}")
    dump(f"create_{element.lower()}")
    seek(image_is(image), "input", ("right", "left"), 8)
    state(f"focus {image}")
    shot(f"create_{element.lower()}_focus")
    press("a", 3)
    state(f"created {image}")


def files():
    root_dir = os.path.join(ROOT, "out", "userdata", run, "figures")
    found = []
    for f in sorted(glob.glob(os.path.join(root_dir, "**", "*.dump"), recursive=True)):
        b = open(f, "rb").read()
        fid, var = struct.unpack_from("<H", b, 0x10)[0], struct.unpack_from("<H", b, 0x1C)[0]
        found.append(f"{os.path.relpath(f, root_dir)} {len(b)} bytes id {fid} variant {var:04X}")
    return found


t0 = time.time()
while time.time() - t0 < 220:
    time.sleep(2)
    ref, root = refs()
    if root and m.name(m.path(root, ["current menu", "menu def", "title"])) == "PortalPrompt_AtoJoin":
        break
state(f"{time.time() - t0:.0f}s prompt")
res.extend("file before: " + f for f in files())
if os.environ.get("PICKER_FLOW") == "portal":
    open_item("Choose a Skylander")
    card("On the portal")
    press("a", 4)
    state("portal page (empty portal)")
    shot("portal_page_empty")
    press("b", 3)
    press("b", 3)
    press("b", 4)
    state("closed")
    time.sleep(5)
else:
    open_item("Create a Skylander")
    state("create grid")
    shot("create_grid")
    dump("create_grid")
    create("Fire", "Collection_MinionIcon_105")
    shot("after_create_fire")
    open_item("Create a Skylander")
    create("Life", "Collection_MinionIcon_112")
    res.extend("file after: " + f for f in files())
    open_item("Choose a Skylander")
    state("library grid")
    shot("library_grid")
    dump("library_grid")
    card("Earth")
    press("a", 4)
    seek(image_is("Collection_MinionIcon_Leg"), "input", ("right", "left"), 6)
    state("Earth carousel (Legendary)")
    shot("library_earth_legendary")
    press("b", 3)
    card("Air")
    press("a", 4)
    state("Air carousel")
    shot("library_air")
    press("b", 3)
    pick("Fire", "Collection_MinionIcon_105")
    for i in range(3):
        time.sleep(8)
        g.cmd("input lx=0.0,ly=1.0 60")
        time.sleep(2)
        state(f"play {10 * (i + 1)}s")
        shot(f"play_{10 * (i + 1)}s")
    open_grid()
    card("On the portal")
    press("a", 3)
    state("portal page")
    shot("portal_page")
    dump("portal_page")
    press("b", 3)
    press("b", 3)
    press("b", 4)
    state("closed")
    shot("closed")
av = 0
for f in glob.glob(os.path.join(ROOT, "out/build/rel/logs/*.log")):
    if os.path.getmtime(f) < T_START:
        continue
    for line in open(f, errors="replace"):
        if "access violation" in line.lower():
            av += 1
        elif "portal picker" in line:
            res.append("log: " + line.strip()[-260:])
res.append(f"access violations: {av}")
print(res[-1])
open(os.path.join(out, "result.txt"), "w").write("\n".join(res) + "\n")
g.close()
