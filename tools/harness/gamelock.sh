#!/bin/sh
# Runs a command while it holds a game slot.
#   gamelock.sh <command...>           functional run: shares the game slots (count below)
#   gamelock.sh --timing <command...>  timing run: waits until no other game runs, then runs alone
# A plain `flock $XDG_RUNTIME_DIR/giants-recomp.lock` (older scripts) counts as a timing run.
# Each run appends a line to giants-recomp.lock.log: end time, kind, seconds waited, seconds held,
# exit code, clone folder, command.
# Functional slots: GIANTS_GAME_SLOTS, else the number in ~/.config/giantsrecomp/game-slots, else 2.
L="${XDG_RUNTIME_DIR:-/tmp}/giants-recomp.lock"
t0=$(date +%s)
n="${GIANTS_GAME_SLOTS:-$(head -c 8 "$HOME/.config/giantsrecomp/game-slots" 2>/dev/null | tr -cd 0-9)}"
n="${n:-2}"

if [ "$1" = "--timing" ]; then
  shift
  kind=timing
  # First wait for a moment with no game running, without blocking anyone. After
  # GAMELOCK_PATIENCE seconds (default 600), hold the gate: no new functional run starts. Timing
  # runs hold it shared, so those queued together run back to back after one drain.
  exec 7>"$L"
  until flock -n 7; do
    if [ $(($(date +%s) - t0)) -ge "${GAMELOCK_PATIENCE:-600}" ]; then
      exec 8>"$L.gate"
      flock -s 8
      flock 7
      break
    fi
    sleep 2
  done
else
  kind=functional
  flock "$L.gate" true
  exec 7>"$L"
  flock -s 7
  while :; do
    i=0
    while [ "$i" -lt "$n" ]; do
      exec 9>"$L.slot$i"
      flock -n 9 && break 2
      exec 9>&-
      i=$((i + 1))
    done
    sleep 2
  done
fi

t1=$(date +%s)
"$@"
rc=$?
t2=$(date +%s)
printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$t2" "$kind" $((t1 - t0)) $((t2 - t1)) "$rc" "${PWD##*/}" "$*" \
  | cut -c1-300 >> "$L.log"
exit "$rc"
