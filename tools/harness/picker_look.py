# Helpers for the figure library scripts (picker_create.py, picker_fresh.py, hats_probe.py): boot with two pads,
# shots, the focused item, the element grid's order, seek, pick and play. Run on its own it does nothing.
import glob, re
os.environ.setdefault("PICKER_FLOW", "look")
exec(open(os.path.join(ROOT, "tools/harness/picker_flow.py")).read().split("t0 = time.time()")[0].replace(
    "g = boot(run, extra,", "g = boot(run, [*extra, '--harness_pad2'],").replace("420", os.environ.get("PICKER_EXIT", "560")))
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
    g.cmd("input ly=1.0 60")
    time.sleep(3)
