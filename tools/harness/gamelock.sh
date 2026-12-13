#!/bin/sh
# Runs a command while it holds a game slot.
#   gamelock.sh <command...>           functional run: up to 3 run at once
#   gamelock.sh --timing <command...>  timing run: waits until no other game runs, then runs alone
# A plain `flock $XDG_RUNTIME_DIR/giants-recomp.lock` (older scripts) counts as a timing run.
L="${XDG_RUNTIME_DIR:-/tmp}/giants-recomp.lock"

if [ "$1" = "--timing" ]; then
  shift
  # Holding the gate while waiting stops new functional runs from starving this one.
  exec flock "$L.gate" flock "$L" "$@"
fi

flock "$L.gate" true
exec flock -s "$L" sh -c '
  L="$1"; shift
  while :; do
    for i in 0 1 2; do
      flock -n -E 75 "$L.slot$i" "$@"
      rc=$?
      [ "$rc" -ne 75 ] && exit "$rc"
    done
    sleep 2
  done' gamelock "$L" "$@"
