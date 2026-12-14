# Shared steps for the ui3_* checks; source it from a script run on a live ui1_session.
cd "$(git -C "$(dirname "$0")" rev-parse --show-toplevel 2>/dev/null || pwd)"
S=tools/harness/ui1_send.sh
OUT=${UI3_OUT:-out/ui3}
state() { $S 'exec tools/harness/ui1_page.py' | tail -1; }
page() { echo "$1: $(state)"; }
press() { $S "input $1 4" >/dev/null; $S "sleep ${2:-1.5}" >/dev/null; }
shot() { $S "png $1" >/dev/null; mkdir -p "$OUT"; cp "out/ui1/shots/$1.png" "$OUT/"; }
# open <page key>: presses A until that page is on screen.
open() { i=0; until state | grep -q "'page': '$1'"; do i=$((i+1)); [ $i -gt 6 ] && { echo "no page $1"; return 1; }; press a 2; done; }
# open_text <page title text>: presses A until a page whose title starts with that text is on screen.
open_text() { i=0; until state | grep -q "'page_text': '$1"; do i=$((i+1)); [ $i -gt 6 ] && { echo "no page $1"; return 1; }; press a 2; done; }
# focus <text> <key>: presses <key> until the focused item's text or key contains <text>.
focus() { i=0; until state | grep -q "$1"; do i=$((i+1)); [ $i -gt 16 ] && { echo "no focus $1"; return 1; }; press "$2" 1; done; }
# group <General|Audio|Controls|Graphics>: from the Settings tiles, opens that tile's first page.
group() {
  case $1 in General) k=Options_Item_General ;; Audio) k=Options_AV_Controls ;;
    Controls) k=Options_Controller_TitleButton ;; *) k=Loading_Text ;; esac
  for d in dleft dup dright ddown dleft dup; do state | grep -q "'focus': '$k'" && break; press $d 1; done
  open_text "$1"
}
# title: from boot to the title screen's Choose Play page.
title() {
  $S "sleep 20" >/dev/null; i=0; until state | grep -q "Explain_Autosave"; do i=$((i+1)); [ $i -gt 20 ] && { echo "no title screen"; $S end; exit 1; }; press a 3; done
  press a 4
}
# title_settings: from boot to the title screen's Settings page.
title_settings() { title; press dright; focus "UI_Paused_Options" ddown; open Options_PlayMenu_Title; }
# pause_settings: from boot into story slot 1, then the pause menu's Settings page.
pause_settings() {
  title; focus "Kingdom Adventure" dleft; press a 4; press a 30
  i=0; until state | grep -q "Game Paused"; do i=$((i+1)); [ $i -gt 30 ] && break; press start 5; done
  focus "UI_Paused_Options" dright || focus "UI_Paused_Options" dleft
  open Options_PlayMenu_Title
}
