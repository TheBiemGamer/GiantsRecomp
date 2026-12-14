#!/bin/sh
# Runs the recomp headless and muted in a game slot (gamelock.sh). GIANTS_TIMING=1 makes it a
# timing run, which waits until no other game runs.
# Usage: tools/harness/run.sh [game options...]
# GIANTS_BIN picks another binary (for a baseline build). The SDK libraries load from the binary's
# folder; GIANTS_LIBS overrides that, for a build that keeps them elsewhere.
set -e
cd "$(dirname "$0")/../.."
bin=${GIANTS_BIN:-out/build/rel/giantsrecompiled}
libs=${GIANTS_LIBS:-$(dirname "$bin")}
# The game reads giantsrecomp.toml from the binary's folder, so two binaries compare fairly only
# when both have the same file there (or none).
cfg=$(dirname "$bin")/giantsrecomp.toml
[ -f "$cfg" ] && echo "run.sh: $cfg sets options for this run" >&2
# Each run gets its own saves folder: the default one is shared by every instance on the machine.
userdata="$PWD/out/userdata/${GIANTS_RUN:-run-$(date +%Y%m%d-%H%M%S)-$$}"
mkdir -p "$userdata"
# A real portal on this machine must not join a test run: software portal unless the options name a mode.
case " $* " in *" --portal_mode"*) ;; *) set -- "$@" --portal_mode=software ;; esac
lock="tools/harness/gamelock.sh"
[ "${GIANTS_TIMING:-0}" = 1 ] && lock="$lock --timing"
exec $lock \
  systemd-run --user --scope -q -p MemoryMax=8G \
  env SDL_VIDEODRIVER=x11 LD_LIBRARY_PATH="$libs" \
  gamescope --backend headless -W 1280 -H 720 -- "$bin" --audio_mute --physical_input=false --user_data_root "$userdata" "$@"
