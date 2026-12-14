#!/bin/sh
# Level 213: the guest frame at which the game first writes the figure (it reads the figure in
# then), and the wall-clock seconds since the first frame. A timing run: it waits until it runs alone.
# Usage: tools/harness/figure_time.sh <figure.dump> <out-dir> [game options...]
set -e
here=$(cd "$(dirname "$0")" && pwd)
fig=$1 out=$(realpath -m "$2")
shift 2
mkdir -p "$out"
cp "$fig" "$out/figure.dump"
rm -f "$out/ctl.sock"
GIANTS_TIMING=${GIANTS_TIMING:-1} "$here/run.sh" --portal_figure "$out/figure.dump" --harness_socket "$out/ctl.sock" \
  --harness_exit 600 "$@" > "$out/log.txt" 2>&1 &
python3 - "$out/ctl.sock" "$out/figure.dump" <<'PY'
import json, os, socket, sys, time
path, fig = sys.argv[1], sys.argv[2]
for _ in range(7200):  # the slot may be held by other runs for a long time
    try:
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.connect(path)
        break
    except OSError:
        time.sleep(1)
f = s.makefile("rw")
def cmd(c):
    f.write(c + "\n"); f.flush(); return json.loads(f.readline())
original = open(fig, "rb").read()
first = None
while True:
    frame = cmd("status")["frame"]
    if first is None and frame > 0:
        first = time.monotonic()
    if open(fig, "rb").read() != original:
        print(f"first figure write: guest frame {frame}, {time.monotonic() - first:.1f} s after the first frame")
        break
    if frame > 30 * 300:
        print("no figure write in 300 harness seconds")
        break
    time.sleep(0.05)
f.write("quit\n"); f.flush()
PY
wait
