#!/usr/bin/env python3
"""Walks objects of an extracted .bld (level.bld) through `grtool at`, for reading menu scripts offline."""
import functools, re, subprocess, sys

GRTOOL = "/home/agent/Documents/GitHub/giants-shared/grtool"


class Bld:
    def __init__(self, path):
        self.path = path

    @functools.lru_cache(maxsize=None)
    def at(self, addr):
        out = subprocess.run([GRTOOL, "at", self.path, hex(addr)], capture_output=True, text=True).stdout
        lines = out.splitlines()
        m = re.match(r"(\S+) @ (0x[0-9a-f]+) \(size (0x[0-9a-f]+)\)", lines[0]) if lines else None
        if not m or m[1] == "<not":
            return None
        fields = []
        for l in lines[1:]:
            f = re.match(r"\s+\+(\w+) (\w+) ?(.*)", l)
            if f:
                fields.append((int(f[1], 16), int(f[2], 16), f[3].strip()))
        return {"type": m[1], "addr": int(m[2], 16), "size": int(m[3], 16), "fields": fields}

    def name(self, o):
        for off, v, ann in o["fields"]:
            if off == 8 and ann.startswith('"'):
                return ann.strip('"')
        return ""

    def refs(self, o):
        """(offset, target address) of every pointer field."""
        for off, v, ann in o["fields"]:
            m = re.search(r"-> \S+ @ (0x[0-9a-f]+)", ann)
            if m:
                yield off, int(m[1], 16)

    def short(self, o):
        bits = []
        for off, v, ann in o["fields"]:
            if off < 0xc or (v == 0 and not ann):
                continue
            bits.append(f"+{off:x}={ann if ann else hex(v)}")
        return f"{o['type']}@{o['addr']:#x} {self.name(o)!r} " + " ".join(bits)

    def tree(self, addr, depth=0, maxdepth=6, seen=None, out=sys.stdout):
        seen = set() if seen is None else seen
        o = self.at(addr)
        if o is None:
            return
        out.write("  " * depth + self.short(o) + ("  (seen)" if addr in seen else "") + "\n")
        if addr in seen or depth >= maxdepth:
            return
        seen.add(addr)
        for off, t in self.refs(o):
            self.tree(t, depth + 1, maxdepth, seen, out)


if __name__ == "__main__":
    b = Bld(sys.argv[1])
    b.tree(int(sys.argv[2], 16), maxdepth=int(sys.argv[3]) if len(sys.argv) > 3 else 4)


def ptr_array(b, addr, count):
    """Targets of a pointer array (an OpCodeList's data, a set's members), read through `grtool at` windows."""
    out = []
    a = addr
    while len(out) < count:
        r = subprocess.run([GRTOOL, "at", b.path, hex(a)], capture_output=True, text=True).stdout.splitlines()
        for l in r[1:]:
            m = re.search(r"-> \S+ @ (0x[0-9a-f]+)", l)
            out.append(int(m[1], 16) if m else 0)
            if len(out) == count:
                break
        a += 0x40
    return out


def code_list(b, script_info):
    """The ops of a tfbScriptInfo in order."""
    si = b.at(script_info)
    ocl = dict((o, t) for o, t in b.refs(si))[0x14]
    o = b.at(ocl)
    count = [v for off, v, a in o["fields"] if off == 0xc][0]
    data = dict((off, t) for off, t in b.refs(o))[0x14]
    return ptr_array(b, data, count)


STACKS = ("ReferenceStack", "RHSReferenceStack", "SetStack", "ScriptGroupStack", "ValueStack", "RHSValueStack")


def stack_path(b, addr):
    """Names along a reference/set stack, e.g. 'menu control data/item def/button action macros'."""
    o = b.at(addr)
    if not o or o["type"] not in STACKS:
        return ""
    f = {off: v for off, v, a in o["fields"]}
    refs = dict(b.refs(o))
    if 0x14 not in refs:
        return ""
    names = []
    for t in ptr_array(b, refs[0x14], f.get(0xc, 0)):
        to = b.at(t) if t else None
        if not to:
            names.append("?")
            continue
        n = b.name(to)
        if to["type"] in ("OpCreateVariable", "OpMacroParameter", "OpFindVariable"):
            n = next((a.strip('"') for off, v, a in to["fields"] if off in (0x1c, 0x24) and a.startswith('"')), n)
        names.append(f"{n or to['type']}")
    return "/".join(names)


def describe(b, addr):
    o = b.at(addr)
    if not o:
        return hex(addr)
    parts = [o["type"], repr(b.name(o))]
    for off, t in b.refs(o):
        to = b.at(t)
        if to and to["type"] in STACKS:
            parts.append(f"+{off:x}[{stack_path(b, t)}]")
        elif to:
            parts.append(f"+{off:x}->{to['type']}:{b.name(to)}")
    return " ".join(parts)
