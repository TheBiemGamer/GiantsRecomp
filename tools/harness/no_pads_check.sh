#!/bin/sh
# Shows which input devices a harness game opens: runs the game twice in one game slot, with
# physical input on (as a player runs it) and with --physical_input=false (as the harness runs it),
# and logs every open of /dev/input, /dev/hidraw and /dev/uinput through an LD_PRELOAD shim.
# Usage: tools/harness/no_pads_check.sh [seconds]   (needs gcc; writes out/no_pads/)
set -e
[ "$GAME_SLOT_HELD" = 1 ] || exec "$(dirname "$0")/gamelock.sh" env GAME_SLOT_HELD=1 "$0" "$@"
cd "$(dirname "$0")/../.."
out="$PWD/out/no_pads"
secs=${1:-25}
mkdir -p "$out"
cat > "$out/devopen.c" <<'C'
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void note(const char* p, int r) {
  if (!p || (strncmp(p, "/dev/input", 10) && strncmp(p, "/dev/hidraw", 11) && strncmp(p, "/dev/uinput", 11))) return;
  FILE* f = fopen(getenv("DEVOPEN_LOG"), "a");
  if (f) { fprintf(f, "open %s -> %d errno %d\n", p, r, r < 0 ? errno : 0); fclose(f); }
}
#define WRAP(name) int name(const char* p, int fl, ...) { static int (*real)(const char*, int, ...); \
  if (!real) real = dlsym(RTLD_NEXT, #name); va_list a; va_start(a, fl); int m = va_arg(a, int); va_end(a); \
  int r = real(p, fl, m), e = errno; note(p, r); errno = e; return r; }
#define WRAPAT(name) int name(int d, const char* p, int fl, ...) { static int (*real)(int, const char*, int, ...); \
  if (!real) real = dlsym(RTLD_NEXT, #name); va_list a; va_start(a, fl); int m = va_arg(a, int); va_end(a); \
  int r = real(d, p, fl, m), e = errno; note(p, r); errno = e; return r; }
WRAP(open) WRAP(open64) WRAPAT(openat) WRAPAT(openat64)
C
gcc -shared -fPIC -O2 -o "$out/devopen.so" "$out/devopen.c" -ldl
bin="$PWD/out/build/rel/giantsrecompiled"
for mode in true false; do
  log="$out/opens-physical_input-$mode.txt"
  : > "$log"
  rm -rf "$out/userdata-$mode"
  systemd-run --user --scope -q -p MemoryMax=8G env SDL_VIDEODRIVER=x11 LD_LIBRARY_PATH="$(dirname "$bin")" \
    gamescope --backend headless -W 1280 -H 720 -- env LD_PRELOAD="$out/devopen.so" DEVOPEN_LOG="$log" \
    "$bin" --audio_mute --physical_input=$mode --portal_mode=software --user_data_root="$out/userdata-$mode" \
    --harness_script="none:5,a:0.5" --harness_exit="$secs" > "$out/game-$mode.log" 2>&1 || true
  echo "physical_input=$mode: $(sort -u "$log" | wc -l) device opens ($log)"
  sort -u "$log" | sed 's/^/  /'
done
