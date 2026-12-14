#!/bin/sh
# Boots the title screen once with the current giantsrecomp.toml (no --skip_intro flag) and prints
# the skip_intro value, how many logo movies were cut and saves the frame at 8 s as
# out/ui2/intro_8s_<name>.png. Usage: ui2_intro.sh <name>, under gamelock.sh.
cd "$(dirname "$0")/../.."
python3 -c 'import sys; sys.path.insert(0, "tools/harness"); import ui1_game; ui1_game.make_fe_rom()'
SDL_VIDEODRIVER=x11 LD_LIBRARY_PATH=thirdparty/rexglue-sdk/out/linux-amd64 \
  gamescope --backend headless -W 1280 -H 720 -- ./out/build/rel/giantsrecompiled --audio_mute --physical_input=false --portal_mode=software \
  --game_data_root "$PWD/out/fe/rom" --user_data_root "$PWD/out/userdata/ui2_intro_$1" --harness_exit 20 --harness_shots 8:out/ui2/intro_8s.ppm > out/ui2/intro_game.log 2>&1
L=$(ls -t out/build/rel/logs/*.log | head -1)
grep -h "^skip_intro" out/build/rel/giantsrecomp.toml
echo "logo movies cut: $(grep -cE 'Skipping (intro logo )?movie \(' "$L")"
python3 tools/harness/ppm2png.py out/ui2/intro_8s.ppm && mv out/ui2/intro_8s.png "out/ui2/intro_8s_$1.png"
echo "frame at 8 s: out/ui2/intro_8s_$1.png"
