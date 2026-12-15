#!/bin/sh
# GFX5 checks, one game at a time: the Graphics rows in PC Settings (title screen), the grade on
# the pause-menu background, then idle and walking Level 213 captures with each effect.
#   gfx5_checks.sh [out-dir]   (default out/gfx5/final)
set -u
cd "$(dirname "$0")/../.."
O="${1:-out/gfx5/final}"
mkdir -p "$O"
G() { chrt -i 0 nice -n 19 python3 tools/harness/gamectl.py --run gfx5 "$@"; }

G start --exit 400 > "$O/menu.log" 2>&1
{ G menu title; G menu pc; G menu focus Graphics down; G menu press a; G menu items
  G shot "$O/menu_graphics.png"; G menu focus More down; G menu press a; G menu items
  G shot "$O/menu_graphics2.png"; G menu focus Ambient down; G menu press right; G menu state
  G menu focus Soft down; G menu press right; G menu state; G shot "$O/menu_graphics2_on.png"
  G stop; } >> "$O/menu.log" 2>&1
# The menu saves to the giantsrecomp.toml next to the binary; later runs must not read it.
grep -E "ambient_occlusion|soft_shadows" out/build/rel/giantsrecomp.toml >> "$O/menu.log" 2>&1
rm -f out/build/rel/giantsrecomp.toml

G start --level --exit 400 > "$O/pause.log" 2>&1
{ G menu pause; G set color_grade off; G step 3; G shot "$O/pause_off.png"
  G set color_grade vivid; G step 3; G shot "$O/pause_vivid.png"; G stop; } >> "$O/pause.log" 2>&1

I() { n=$1; shift; chrt -i 0 nice -n 19 python3 tools/harness/capture.py --script= --frames 2250,3000,3750,4500 --out "$O/$n" "$@" > "$O/$n.log" 2>&1; echo "$n rc=$?"; }
W() { n=$1; shift; chrt -i 0 nice -n 19 python3 tools/harness/capture.py --frames 2700,3300,3900,4500,5100,5700 --out "$O/$n" "$@" > "$O/$n.log" 2>&1; echo "$n rc=$?"; }
I off1
I off2
I ao0 "--extra=--ambient_occlusion=true --debug_pixel_constant_override=1ABE8431B29F3C7A:1:3=0"
I ao1 --extra=--ambient_occlusion=true
I ss1 --extra=--soft_shadows=true
I viv --extra=--color_grade=vivid
I all "--extra=--ambient_occlusion=true --soft_shadows=true --color_grade=vivid"
W walk_off
W walk_ss --extra=--soft_shadows=true
W walk_all "--extra=--ambient_occlusion=true --soft_shadows=true --color_grade=vivid"
