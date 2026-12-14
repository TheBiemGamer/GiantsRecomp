#!/bin/sh
# Runs the game headless and muted in a game slot (gamelock.sh): tsap1_run.sh <log> [game options...]
# GIANTS_BIN picks another binary (its SDK library next to it), for a baseline build.
set -e
cd "$(dirname "$0")/../.."
log="$1"; shift
mkdir -p "$(dirname "$log")"
lock=tools/harness/gamelock.sh
[ -x "$lock" ] || lock=../GiantsRecomp-coord/tools/harness/gamelock.sh
bin=${GIANTS_BIN:-out/build/rel/giantsrecompiled}
libs=thirdparty/rexglue-sdk/out/linux-amd64
[ -n "$GIANTS_BIN" ] && libs=$(dirname "$GIANTS_BIN")
# A real portal on this machine must not join a test run: software portal unless the options name a mode.
case " $* " in *" --portal_mode"*) ;; *) set -- "$@" --portal_mode=software ;; esac
LD_LIBRARY_PATH=$libs SDL_VIDEODRIVER=x11 \
  "$lock" timeout 590 \
  gamescope --backend headless -W 1280 -H 720 -- \
  "$bin" --audio_mute --physical_input=false "$@" > "$log" 2>&1 || true
