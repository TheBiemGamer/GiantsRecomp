"""Run through ui1_session `exec`: reports the current menu page title and the focused item's title.

Finds the "menu control data" structure from the probe's log line (--ui1_probe=true)."""
import glob, os, re

VT_STRUCT, VT_REF = 0x820E1038, 0x820DF750


def members(s):
    lst = g.u32(s + 0x18)
    n, arr = g.u32(lst + 8), g.u32(lst + 0x14)
    raw = g.peek(arr, 4 * n)
    return [int.from_bytes(raw[4 * i:4 * i + 4], "big") for i in range(n)]


def member(s, name):
    if not s or g.u32(s) != VT_STRUCT:
        return 0
    for x in members(s):
        if g.cstr(g.u32(x + 8)) == name:
            return x
    return 0


def target(ref):
    return g.u32(ref + 0x1C) if ref else 0


def text(s):
    t = target(member(s, "title"))
    raw = g.peek(g.u32(t + 0x18), 64) if t else b""
    return raw.decode("utf-16-be", "replace").split("\0")[0]


def title(s):
    t = target(member(s, "title"))
    return g.cstr(g.u32(t + 8)) if t else ""


# Newest log first; a busy run rotates the line out of the newest file.
logs = sorted(glob.glob(os.path.join(ROOT, "out/build/rel/logs/*.log")), key=os.path.getmtime, reverse=True)
root = 0
for f in logs[:30]:
    for line in open(f, errors="replace"):
        m = re.search(r"(?:ui1: menu control data ref \w+ -> struct|game_ui: menu control data \w+ ->) (\w+)", line)
        if m:
            root = int(m[1], 16)
    if root:
        break
if not root:
    result = "no root yet"
else:
    page = target(member(root, "current menu"))
    sel = target(member(target(member(root, "input scratch")), "selection cur"))
    result = {"page": title(target(member(page, "menu def"))), "page_text": text(target(member(page, "menu def"))),
              "focus": title(target(member(sel, "item def"))),
              "focus_text": text(target(member(sel, "item def")))}
