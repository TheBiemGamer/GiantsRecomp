#!/usr/bin/env python3
"""Pass summary of one frame from an extended draw log (patches/sdk-draw-log.patch with the GFXP
additions): gfxp_frame.py <draw_log.txt> [swap index]. Groups consecutive draws by colour target,
depth target and MSAA; prints shader hashes, depth state and textures per group, and every copy."""
import collections, re, sys

path = sys.argv[1]
want = int(sys.argv[2]) if len(sys.argv) > 2 else None
frames, cur = [], []
for line in open(path, errors="replace"):
    if line.startswith("S "):
        frames.append((line.split()[1], cur))
        cur = []
    else:
        cur.append(line.rstrip("\n"))
idx, lines = frames[0] if want is None else next(f for f in frames if int(f[0]) == want)
print(f"swap {idx}: {sum(l.startswith('D ') for l in lines)} draws")

DR = re.compile(r"D (\d+) vs (\w+) ps (\w+) idx (\d+) rt0 base (\d+) fmt (\d+) pitch (\d+) msaa (\d+) scissor_br (\d+)x(\d+)")
ZR = re.compile(r"Z base (\d+) fmt (\d+) en (\d+) wr (\d+) func (\d+) st (\d+) \| cmask (\w+)")
groups, g, last = [], None, None
i = 0
while i < len(lines):
    l = lines[i]
    if l.startswith("D "):
        m = DR.match(l)
        z = ZR.search(lines[i + 1]) if i + 1 < len(lines) else None
        tex = []
        j = i + 2
        while j < len(lines) and lines[j].startswith(("  T", "  K")):
            if lines[j].startswith("  T"):
                tex.append(lines[j].strip())
            j += 1
        zen = z and z.group(3) == "1"
        key = (m.group(5), m.group(6), m.group(7), m.group(8), m.group(9) + "x" + m.group(10),
               z.group(1) if zen else "-", z.group(2) if zen else "-")
        if not g or g["key"] != key:
            g = {"key": key, "first": int(m.group(1)), "n": 0, "ps": collections.Counter(), "zs": collections.Counter(),
                 "tex": collections.Counter(), "cmask": collections.Counter()}
            groups.append(g)
        g["n"] += 1
        g["ps"][m.group(3)[:6]] += 1
        if z:
            g["zs"][f"en{z.group(3)} wr{z.group(4)} f{z.group(5)}"] += 1
            g["cmask"][z.group(7)] += 1
        for t in tex:
            p = t.split()
            g["tex"][f"{p[2]} f{p[4]} {p[7]}"] += 1
        i = j
    elif l.startswith("C "):
        groups.append({"copy": l + " |" + (lines[i + 1] if i + 1 < len(lines) else "")})
        g = None
        i += 2
    else:
        i += 1
for g in groups:
    if "copy" in g:
        print("  COPY", g["copy"])
        continue
    rt, fmt, pitch, msaa, sc, zb, zf = g["key"]
    print(f"draws {g['first']}+{g['n']}: rt base {rt} fmt {fmt} pitch {pitch} msaa {msaa} scissor {sc} | Z base {zb} fmt {zf} | "
          f"{dict(g['zs'])} cmask {dict(g['cmask'])}")
    print(f"    ps {dict(g['ps'].most_common(8))}")
    if g["tex"]:
        print(f"    tex {dict(g['tex'].most_common(8))}")
