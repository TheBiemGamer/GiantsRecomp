# ui1_session `exec` script: the game's frame rate over 3 s, its RSS and its VRAM (AMD drm fdinfo), for LIVE1.
import os, time

def game_pid(root):
    for p in os.listdir("/proc"):
        if p.isdigit():
            try:
                if open(f"/proc/{p}/comm").read().strip().startswith("giantsrecompile") and \
                        os.path.realpath(f"/proc/{p}/cwd") == root:
                    return int(p)
            except OSError:
                pass

pid = game_pid(ROOT)
rss = int(next(l for l in open(f"/proc/{pid}/status") if l.startswith("VmRSS")).split()[1]) // 1024
vram, seen = 0, set()
for fd in os.listdir(f"/proc/{pid}/fdinfo"):
    try:
        info = dict(l.split(":", 1) for l in open(f"/proc/{pid}/fdinfo/{fd}") if ":" in l)
    except OSError:
        continue
    cid = info.get("drm-client-id", "").strip()
    if cid and cid not in seen and "drm-memory-vram" in info:
        seen.add(cid)
        vram += int(info["drm-memory-vram"].split()[0]) // 1024
a, t0 = g.cmd("status"), time.time()
time.sleep(3)
b, t1 = g.cmd("status"), time.time()
result = {"fps": round((b["frame"] - a["frame"]) / (t1 - t0), 1), "rss_mb": rss, "vram_mb": vram, "pid": pid}
try:  # the game's X window inside gamescope: size and full screen state
    from Xlib import X, display
    env = dict(e.split("=", 1) for e in open(f"/proc/{pid}/environ").read().split("\0") if "=" in e)
    d = display.Display(env["DISPLAY"])
    wins = [w for w in d.screen().root.query_tree().children if w.get_attributes().map_state == X.IsViewable]
    w = wins[-1]
    geo = w.get_geometry()
    state = w.get_full_property(d.intern_atom("_NET_WM_STATE"), X.AnyPropertyType)
    full = d.intern_atom("_NET_WM_STATE_FULLSCREEN")
    result["window"] = f"{geo.width}x{geo.height}" + (" full" if state and full in state.value else "")
    d.close()
except Exception as e:
    result["window"] = f"? {e}"
