#!/bin/sh
# Front-end boot check: a copy of rom/ that starts at the title screen (startLevel="Title"),
# intro movies on, 60 harness seconds, frames every 10 s into <out-dir>.
# Usage: tools/harness/frontend.sh <out-dir> [game options...]
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=$(realpath -m "$1")
shift
cd "$here/../.."
if [ ! -f out/fe/rom/default.xex ]; then
  mkdir -p out/fe
  cp -a --reflink=auto rom out/fe/
fi
# sed -i writes a new file, so the copy-on-write original in rom/ stays as it is.
sed -i 's/startLevel = "[^"]*"/startLevel = "Title"/' out/fe/rom/alchemy.xml
mkdir -p "$out"
shots=$(for s in 10 20 30 40 50 59; do printf "%s:%s/s%03d.ppm," "$s" "$out" "$s"; done)
"$here/run.sh" --game_data_root out/fe/rom --skip_intro=false --harness_shots "$shots" \
  --harness_exit 60 "$@" > "$out/log.txt" 2>&1
echo "exit $?"
grep -cE "invalid or unregistered|FATAL|Segmentation|Aborted" "$out/log.txt" || true
