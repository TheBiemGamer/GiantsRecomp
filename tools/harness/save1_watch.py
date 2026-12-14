#!/usr/bin/env python3
"""Logs file events under a folder (inotify, recursive) with ms timestamps: save1_watch.py <dir> <log> [<event> <path part>]
Shows when the game opens, writes, renames and closes save and figure files. Stops on SIGTERM.
With <event> <path part> (e.g. DELETE Save_Slot_1.xsg) it SIGKILLs the game whose command line names <dir>
at the first such event: a crash in the middle of a save."""
import ctypes, os, struct, sys, time

IN = {0x2: "MODIFY", 0x8: "CLOSE_WRITE", 0x20: "OPEN", 0x40: "MOVED_FROM", 0x80: "MOVED_TO",
      0x100: "CREATE", 0x200: "DELETE", 0x4: "ATTRIB"}
MASK = 0x2 | 0x8 | 0x20 | 0x40 | 0x80 | 0x100 | 0x200 | 0x4
libc = ctypes.CDLL(None, use_errno=True)
root, logp = sys.argv[1], sys.argv[2]
kill_ev, kill_part = (sys.argv[3], sys.argv[4]) if len(sys.argv) > 4 else (None, None)

def game_pid():
    for pid in filter(str.isdigit, os.listdir("/proc")):
        try:
            cmd = open(f"/proc/{pid}/cmdline", "rb").read().split(b"\0")
        except OSError:
            continue
        if cmd and cmd[0].endswith(b"giantsrecompiled") and root.encode() in b" ".join(cmd):
            return int(pid)
fd = libc.inotify_init()
wd = {}

def add(path):
    w = libc.inotify_add_watch(fd, path.encode(), MASK)
    if w >= 0:
        wd[w] = path

os.makedirs(root, exist_ok=True)
for d, _, _ in os.walk(root):
    add(d)
t0 = time.monotonic()
with open(logp, "w", buffering=1) as log:
    log.write(f"# start {time.time():.3f}\n")
    while True:
        buf = os.read(fd, 65536)
        now = time.monotonic() - t0
        i = 0
        while i < len(buf):
            w, mask, _, n = struct.unpack_from("iIII", buf, i)
            name = buf[i + 16:i + 16 + n].rstrip(b"\0").decode(errors="replace")
            i += 16 + n
            path = os.path.join(wd.get(w, "?"), name)
            if mask & 0x40000000 and mask & 0x100:  # new folder
                for d, _, _ in os.walk(path):
                    add(d)
            ev = "|".join(v for k, v in IN.items() if mask & k)
            size = os.path.getsize(path) if os.path.isfile(path) else -1
            log.write(f"{now:10.4f} {ev:12} {size:6} {os.path.relpath(path, root)}\n")
            if kill_ev and kill_ev in ev.split("|") and kill_part in path:
                pid = game_pid()
                if pid:
                    os.kill(pid, 9)
                log.write(f"{time.monotonic() - t0:10.4f} KILLED pid {pid}\n")
                kill_ev = None
