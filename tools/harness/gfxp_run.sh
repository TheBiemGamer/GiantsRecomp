#!/bin/sh
# Functional headless run of Level 213 in a game slot, with its own save folder and Spyro on the portal.
#   gfxp_run.sh <name> <guest seconds> [game options as --name=value...]
# Writes into out/gfxp/<name>/. Needs a Spyro .dump at out/gfxp/spyro.dump.
set -e
C="$(cd "$(dirname "$0")/../.." && pwd)"
N="$1"; S="$2"; shift 2
O="$C/out/gfxp/$N"; mkdir -p "$O/userdata/figures"
[ -d "$O/userdata/B13EBABEBABEBABE" ] || cp -a "$HOME/.local/share/giantsrecomp/." "$O/userdata/" 2>/dev/null || true
cp "$C/out/gfxp/spyro.dump" "$O/figure.dump"
cd "$C"
# The build leaves the GPU plugin next to the binary stale when only the SDK changed.
L="$C/thirdparty/rexglue-sdk/out/linux-amd64/librexgpu-xenos.so"
[ "$L" -nt "$C/out/build/rel/librexgpu-xenos.so" ] && cp "$L" "$C/out/build/rel/"
# A real portal on this machine must not join a test run: software portal unless the options name a mode.
case " $* " in *" --portal_mode"*) ;; *) set -- "$@" --portal_mode=software ;; esac
SDL_VIDEODRIVER=x11 LD_LIBRARY_PATH="$C/thirdparty/rexglue-sdk/out/linux-amd64" \
  exec "$C/tools/harness/gamelock.sh" timeout -k 10 600 gamescope --backend headless -W 1280 -H 720 -- \
  "$C/out/build/rel/giantsrecompiled" --audio_mute --physical_input=false --game_data_root="$C/rom" \
  --user_data_root="$O/userdata" --portal_figure="$O/figure.dump" --harness_exit="$S" "$@" > "$O/log.txt" 2>&1
