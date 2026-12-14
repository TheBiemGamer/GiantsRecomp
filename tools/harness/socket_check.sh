#!/bin/sh
# Runs level 213 with the control socket and checks its commands with socket_check.py.
# Usage: tools/harness/socket_check.sh <figure.dump> <out-dir> [game options...]
set -e
here=$(cd "$(dirname "$0")" && pwd)
fig=$1 out=$(realpath -m "$2")
shift 2
mkdir -p "$out"
cp "$fig" "$out/figure.dump"
rm -f "$out/ctl.sock"
"$here/run.sh" --portal_figure "$out/figure.dump" --harness_socket "$out/ctl.sock" \
  --harness_exit 600 "$@" > "$out/log.txt" 2>&1 &
python3 "$here/socket_check.py" "$out/ctl.sock" "$out"
wait
