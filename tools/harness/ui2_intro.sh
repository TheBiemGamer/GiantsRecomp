#!/bin/sh
# Boots the title screen once with the current giantsrecomp.toml (no --skip_intro flag) and prints
# the skip_intro value, how many logo movies were cut and the seconds from the first log line to
# the first menu script. Take it under `gamelock.sh --timing`.
cd "$(dirname "$0")/../.."
python3 -c 'import sys; sys.path.insert(0, "tools/harness"); import ui1_game; ui1_game.make_fe_rom()'
before=$(ls out/build/rel/logs/ 2>/dev/null | wc -l)
SDL_VIDEODRIVER=x11 LD_LIBRARY_PATH=thirdparty/rexglue-sdk/out/linux-amd64 \
  gamescope --backend headless -W 1280 -H 720 -- ./out/build/rel/giantsrecompiled --audio_mute \
  --game_data_root "$PWD/out/fe/rom" --harness_exit 45 > out/ui2/intro_game.log 2>&1
L=$(ls -t out/build/rel/logs/*.log | head -1)
grep -h "^skip_intro" out/build/rel/giantsrecomp.toml
echo "logo movies cut: $(grep -c 'Skipping intro logo movie' "$L")"
python3 - "$L" <<'P'
import re, sys, datetime
ts = [(datetime.datetime.strptime(m[1], "%Y-%m-%d %H:%M:%S.%f"), l) for l in open(sys.argv[1], errors="replace")
      if (m := re.match(r"\[(\S+ \S+)\]", l))]
first = next((t for t, l in ts if "game_ui: menu control data" in l), None)
print(f"first menu script after {(first - ts[0][0]).total_seconds():.1f} s" if first else "no menu script")
P
