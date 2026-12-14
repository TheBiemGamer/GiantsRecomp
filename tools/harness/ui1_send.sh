#!/bin/sh
# Sends one command line to a running ui1_session.py and prints its reply.
d="$(cd "$(dirname "$0")/../.." && pwd)/out/ui1"
n=$(wc -l < "$d/session.out")
printf '%s\n' "$1" > "$d/cmd.fifo"
for _ in $(seq 1 600); do
  [ "$(wc -l < "$d/session.out")" -gt "$n" ] && grep -q "^> " "$d/session.out" && sleep 0.2 && tail -n +"$((n+1))" "$d/session.out" && exit 0
  sleep 0.1
done
echo timeout
