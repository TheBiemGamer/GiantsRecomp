# picker_game.py script for the figure library in the game's Collection look (FIG1B): at the prompt
# "Choose a Skylander" opens the element grid, Fire > Eruptor; in play the grid's centre card opens the
# portal page; player 2 picks Spyro from Magic; then player 2's slot page swaps and removes.
# PICKER_FLOW=look (default) | back. Shots, grid/carousel dumps and result.txt go to out/picker/<run>/.
import glob, re
os.environ.setdefault("PICKER_FLOW", "look")
exec(open(os.path.join(ROOT, "tools/harness/picker_flow.py")).read().split("t0 = time.time()")[0].replace(
    "g = boot(run, extra,", "g = boot(run, [*extra, '--harness_pad2'],").replace("420", "560"))
step = [0]


def shot(name):
    step[0] += 1
    png(g, out, f"{step[0]:02d}_{name}")


def focus_item():
    return m.path(root, ["input scratch", "selection cur", "item def"])


def focus_image():
    return m.name(m.target(m.member(focus_item(), "image")))


def state(what):
    say(f"{what}: page {page()[0]!r} focus '{focus()}' image '{focus_image()}' | {portal()}")


def dump(name):
    d = m.path(root, ["current menu", "menu def"])
    lines = [f"page {m.text(m.path(d, ['title']))!r} {d:08X}"]
    for o in m.set_items(m.member(d, "menu options")):
        acts = [m.name(a) for a in m.set_items(m.member(o, "button action macros"))]
        lines.append(f"  {o:08X} {m.text(m.path(o, ['title']))!r} image {m.name(m.target(m.member(o, 'image')))!r} actions {acts}")
    open(os.path.join(out, name + ".txt"), "w").write("\n".join(lines) + "\n")
    res.extend(lines)


def seek(test, pad="input", keys=("right", "down", "left", "up"), n=4):
    """Moves focus with each direction up to n times until test() holds."""
    if test():
        return True
    for k in keys:
        for _ in range(n):
            g.cmd(f"{pad} {k} 6")
            time.sleep(0.8)
            if test():
                return True
    return test()


GRID = ["Life", "Earth", "Water", "Magic", "On the portal", "Tech", "Fire", "Air", "Undead"]


def on_centre():
    """The centre card names the figures on the portal, so it is the card whose text is no element's."""
    f = focus()
    return bool(f) and not any(f.startswith(c) for c in GRID if c != "On the portal")


def card(name, pad="input"):
    """Moves focus on the 3x3 element grid (the game's order) to the card whose text starts with name."""
    for _ in range(6):
        cur = next((i for i, c in enumerate(GRID) if focus().startswith(c)), 4 if on_centre() else -1)
        want = GRID.index(name)
        if cur == want or cur < 0:
            break
        k = "down" if want // 3 > cur // 3 else "up" if want // 3 < cur // 3 else "right" if want > cur else "left"
        g.cmd(f"{pad} {k} 6")
        time.sleep(0.8)
    return focus().startswith(name) or (name == "On the portal" and on_centre())


def text_starts(p):
    return lambda: focus().startswith(p)


def image_is(p):
    return lambda: focus_image().startswith(p)


def wait_page(title, secs=20):
    t = time.time()
    while time.time() - t < secs:
        if page()[0] == title or m.name(m.path(root, ["current menu", "menu def", "title"])) == title:
            return time.time() - t
        time.sleep(0.25)
    return -1


def open_grid(pad="input"):
    """A prompt opens the grid by itself; elsewhere START opens the pause menu, whose item opens it."""
    took = wait_page("Sky2CollectionMenu_Title", 4)
    for _ in range(2 if took < 0 else 0):
        if m.name(m.path(root, ["current menu", "menu def", "title"])) != "Game Paused":
            g.cmd(f"{pad} start 6")
            time.sleep(3)
        seek(lambda: focus() in OURS, pad, ("right", "left"), 8)
        g.cmd(f"{pad} a 6")
        if (took := wait_page("Sky2CollectionMenu_Title")) >= 0:
            break
    time.sleep(2)
    say(f"grid shown {took:.1f}s after A")


def pick(element, image, pad="input"):
    card(element, pad)
    g.cmd(f"{pad} a 6")
    time.sleep(4)
    state(f"{element} carousel")
    shot(f"carousel_{element.lower()}")
    dump(f"carousel_{element.lower()}")
    seek(image_is(image), pad, ("right", "left"), 6)
    state(f"focus {image}")
    shot(f"carousel_{element.lower()}_focus")
    g.cmd(f"{pad} a 6")
    time.sleep(3)
    state(f"picked {image}")


def play(secs=18):
    time.sleep(secs)
    g.cmd("input lx=0.0,ly=1.0 60")
    time.sleep(3)


t0 = time.time()
while time.time() - t0 < 220:
    time.sleep(2)
    ref, root = refs()
    if root and m.name(m.path(root, ["current menu", "menu def", "title"])) == "PortalPrompt_AtoJoin":
        break
state(f"{time.time() - t0:.0f}s prompt")
shot("prompt")
time.sleep(3)
open_grid()
state("grid at the prompt")
shot("grid_prompt")
dump("grid_prompt")
if os.environ["PICKER_FLOW"] == "back":
    press("b", 4)
    state("after B")
    shot("after_back")
    press("b", 4)
    state("after B B")
else:
    pick("Fire", "Collection_MinionIcon_009")
    shot("after_pick_grid")
    state("B after the pick")
    play()
    state("play")
    shot("play_p1")
    open_grid()
    state("grid in play")
    shot("grid_play")
    card("On the portal")
    press("a", 3)
    state("portal page")
    shot("portal_page")
    press("b", 3)
    card("Air")
    press("a", 4)
    state("Air carousel")
    shot("carousel_air")
    dump("carousel_air")
    press("b", 3)
    press("b", 3)
    press("b", 4)
    state("closed")
    time.sleep(3)
    # Player 2 joins on the second pad and picks Spyro from Magic.
    g.cmd("input2 a 6")
    time.sleep(5)
    state("P2 joined")
    shot("p2_prompt")
    open_grid("input2")
    state("P2 grid")
    shot("p2_grid")
    pick("Magic", "Collection_MinionIcon_016", "input2")
    time.sleep(4)
    state("P2 B after the pick")
    play()
    state("play with P2")
    shot("play_p2")
    # Swap player 2 to Lightning Rod on its slot page, then remove.
    open_grid()
    card("On the portal")
    press("a", 3)
    state("portal page with two")
    shot("portal_page_two")
    dump("portal_page_two")
    seek(text_starts("P2"), keys=("right",), n=4)
    press("a", 3)
    state("P2 slot page")
    shot("slot_page")
    seek(text_starts("Lightning Rod"), keys=("right",), n=8)
    press("a", 3)
    state("swapped P2 to Lightning Rod")
    press("b", 3)
    press("b", 4)
    state("B B after swap")
    play()
    state("play after swap")
    shot("play_swapped")
    open_grid()
    card("On the portal")
    press("a", 3)
    seek(text_starts("P2"), keys=("right",), n=4)
    press("a", 3)
    state("P2 slot page again")
    press("a", 3)  # Remove is first and focused
    state("removed P2")
    press("b", 3)
    press("b", 4)
    time.sleep(8)
    state("after remove")
    shot("after_remove")
av = 0
for f in glob.glob(os.path.join(ROOT, "out/build/rel/logs/*.log")):
    if os.path.getmtime(f) < T_START:
        continue
    for line in open(f, errors="replace"):
        if "access violation" in line.lower():
            av += 1
        elif "portal picker" in line:
            res.append("log: " + line.strip()[-220:])
res.append(f"access violations: {av}")
print(res[-1])
open(os.path.join(out, "result.txt"), "w").write("\n".join(res) + "\n")
g.close()
