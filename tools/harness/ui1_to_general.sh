#!/bin/sh
# Drives a fresh ui1_session run to the in-game pause menu > Settings > General page (starts Story on save slot 1).
cd "$(dirname "$0")/../.."
S=tools/harness/ui1_send.sh
page() { $S 'exec tools/harness/ui1_page.py' | tail -1; }
$S 'sleep 24' >/dev/null
i=0
until page | grep -q "SG_Slot"; do
  i=$((i+1)); [ $i -gt 12 ] && { echo "no save slot page"; exit 1; }
  $S 'input a 4' >/dev/null; $S 'sleep 3.5' >/dev/null
done
$S 'input a 4' >/dev/null
$S 'sleep 50' >/dev/null
$S 'input start 6' >/dev/null; $S 'sleep 2' >/dev/null
$S 'input dright 4' >/dev/null; $S 'sleep 1' >/dev/null
$S 'input a 4' >/dev/null; $S 'sleep 2' >/dev/null
$S 'input a 4' >/dev/null; $S 'sleep 2' >/dev/null
page
