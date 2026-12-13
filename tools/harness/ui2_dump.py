"""Run through ui1_session `exec`: dumps script structures of the open menu as a tree.

Edit WHAT below or set it from the command: `exec tools/harness/ui2_dump.py` dumps the current page def,
its page info and every item info, 6 levels deep, appended to out/ui2/dump.txt. Values: ValueInfo +0x20, other leaf objects +0x18..+0x30 raw."""
import glob, os, re

VT = {0x820E1038: "struct", 0x820DF750: "ref", 0x820DF2A8: "set", 0x820DF500: "val", 0x820DD548: "str"}


def u(a):
    return g.u32(a) if a else 0


def nm(o):
    return g.cstr(u(o + 8)) if o and u(o + 8) else ""


def mems(s):
    lst = u(s + 0x18)
    n, arr = u(lst + 8), u(lst + 0x14)
    return [u(arr + 4 * i) for i in range(min(n, 256))][::-1]


def member(s, name):
    for m in mems(s) if s and u(s) == 0x820E1038 else []:
        if nm(m) == name:
            return m
    return 0


def dump(o, depth, ind, out, seen):
    if not o:
        return
    vt = u(o)
    kind = VT.get(vt, f"{vt:08X}")
    line = f"{ind}{o:08X} {kind} '{nm(o)}'"
    if kind == "val":
        line += f" = {u(o + 0x20):08X}"
    elif kind == "str":
        line += " '" + g.peek(u(o + 0x18), 48).decode("utf-16-be", "replace").split("\0")[0] + "'"
    elif kind == "set":
        line += f" count {u(u(o + 0x18) + 8)}"
    elif kind not in ("struct", "ref"):
        line += " " + g.peek(o + 0x18, 0x18).hex(" ", 4)
    out.append(line)
    if depth <= 0 or o in seen:
        return
    seen.add(o)
    if kind == "struct":
        for m in mems(o):
            dump(m, depth - 1, ind + "  ", out, seen)
    elif kind == "ref":
        dump(u(o + 0x1C), depth - 1, ind + "  ", out, seen)
    elif kind == "set":
        lst = u(o + 0x18)
        for i in range(min(u(lst + 8), 12)):
            dump(u(u(lst + 0x14) + 4 * i), depth - 1, ind + "  ", out, seen)


logs = sorted(glob.glob(os.path.join(ROOT, "out/build/rel/logs/*.log")), key=os.path.getmtime)
root = 0
for line in open(logs[-1], errors="replace"):
    m = re.search(r"game_ui: menu control data \w+ -> (\w+)", line)
    if m:
        root = int(m[1], 16)
page = u(member(root, "current menu") + 0x1C)
out = []
dump(page, 6, "", out, set())
path = os.path.join(ROOT, "out/ui2/dump.txt")
os.makedirs(os.path.dirname(path), exist_ok=True)
open(path, "a").write("\n".join(out) + "\n----\n")
result = f"{len(out)} lines appended to {path}"
