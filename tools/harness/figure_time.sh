#!/bin/sh
# Seconds from portal start to the game's first read-back of the figure (its first write to the
# figure file) in level 213. Usage: tools/harness/figure_time.sh <figure.dump> <out-dir> [game options...]
set -e
here=$(cd "$(dirname "$0")" && pwd)
fig=$1 out=$(realpath -m "$2")
shift 2
mkdir -p "$out"
cp "$fig" "$out/figure.dump"
cd "$here/../.."
logs=$(dirname "${GIANTS_BIN:-out/build/rel/giantsrecompiled}")/logs
before=$(ls "$logs" 2>/dev/null || true)
"$here/run.sh" --portal_figure "$out/figure.dump" --harness_exit 110 "$@" > "$out/log.txt" 2>&1
new=$(ls "$logs" | grep -vxF "$before" | sed "s|^|$logs/|")
python3 - $new <<'PY'
import datetime, sys
ts = lambda l: datetime.datetime.strptime(l[1:24], "%Y-%m-%d %H:%M:%S.%f")
lines = sorted(l for f in sys.argv[1:] for l in open(f, errors="ignore") if l.startswith("[20"))
start = next(ts(l) for l in lines if "Portal: software" in l)
saved = next((ts(l) for l in lines if "Portal: saved" in l), None)
print("first figure write:", f"{(saved - start).total_seconds():.1f} s" if saved else "none")
PY
