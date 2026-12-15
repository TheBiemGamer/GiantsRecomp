# Helpers for picker_fresh.py on top of picker_look.py: PICKER_OUT_DIR, a grid card by name, the run's figure files.
# Run on its own it does nothing.
import glob, re, struct
exec(open(os.path.join(ROOT, "tools/harness/picker_look.py")).read().split("\nt0 = time.time()\n")[0])
if os.environ.get("PICKER_OUT_DIR"):
    out = os.environ["PICKER_OUT_DIR"]
    os.makedirs(out, exist_ok=True)


def card_in(grid, name, pad="input"):
    for _ in range(10):
        cur = next((i for i, c in enumerate(grid) if focus().startswith(c)), 4 if on_centre() else -1)
        want = grid.index(name)
        if cur == want:
            break
        if cur < 0:  # no focus yet while the grid comes up
            time.sleep(0.5)
            continue
        k = "down" if want // 3 > cur // 3 else "up" if want // 3 < cur // 3 else "right" if want > cur else "left"
        g.cmd(f"{pad} {k} 6")
        time.sleep(0.8)
    return focus().startswith(name)


def files():
    root_dir = os.path.join(ROOT, "out", "userdata", run, "figures")
    found = []
    for f in sorted(glob.glob(os.path.join(root_dir, "**", "*.dump"), recursive=True)):
        b = open(f, "rb").read()
        fid, var = struct.unpack_from("<H", b, 0x10)[0], struct.unpack_from("<H", b, 0x1C)[0]
        found.append(f"{os.path.relpath(f, root_dir)} {len(b)} bytes id {fid} variant {var:04X}")
    return found
