#!/bin/sh
# Downloads the clang, CMake and Ninja that launcher/toolchain.toml pins, so release kits are built
# with the same compiler players build with. Prints the folders to put on PATH, one per line.
# Usage: tools/release/ci_toolchain.sh <linux|windows> <dest>
set -eu
OS="${1:?linux or windows}"
DEST="${2:?dest}"
PINS="$(dirname "$0")/../../launcher/toolchain.toml"
mkdir -p "$DEST"; DEST="$(cd "$DEST" && pwd)"
if [ "$OS" = windows ]; then
  LLVM_KEEP="*/bin/clang.exe */bin/clang++.exe */bin/clang-cl.exe */bin/clang-scan-deps.exe */bin/lld.exe */bin/lld-link.exe
    */bin/ld.lld.exe */bin/llvm-ar.exe */bin/llvm-ranlib.exe */bin/llvm-lib.exe */bin/llvm-rc.exe */bin/llvm-mt.exe */lib/clang/*"
else
  LLVM_KEEP="*/bin/clang */bin/clang++ */bin/clang-[0-9]* */bin/clang-scan-deps */bin/lld */bin/ld.lld
    */bin/llvm-ar */bin/llvm-ranlib */lib/clang/*"
fi

# name url sha256, one line per [[<os>]] entry.
awk -v sec="[[$OS]]" '
  /^\[/ { on = ($0 == sec) }
  on && /^name/ { gsub(/"/, "", $3); n = $3 }
  on && /^url/ { gsub(/"/, "", $3); u = $3 }
  on && /^sha256/ { gsub(/"/, "", $3); print n, u, $3 }
' "$PINS" | while read -r name url sha; do
  file="$DEST/$(basename "$url")"
  curl -fsSL --retry 3 -o "$file" "$url"
  echo "$sha  $file" | sha256sum -c --quiet
  rm -rf "${DEST:?}/$name"; mkdir -p "$DEST/$name"
  case "$file" in
    # LLVM uses a 1 GiB zstd window. Only the compiler, linker, archivers and clang's headers, as the launcher keeps.
    # shellcheck disable=SC2086
    *.tar.zst) set -f; zstd -dc --long=31 "$file" | tar -x -C "$DEST/$name" --strip-components=1 --wildcards $LLVM_KEEP; set +f ;;
    *.tar.gz) tar -xzf "$file" -C "$DEST/$name" --strip-components=1 ;;
    *.zip)
      # Git Bash on the Windows runner has no unzip; 7-Zip is preinstalled there.
      if command -v unzip >/dev/null; then unzip -q "$file" -d "$DEST/$name"; else 7z x -y -bd -o"$DEST/$name" "$file" >/dev/null; fi
      # cmake's zip has one top folder; ninja's has none.
      top="$(ls "$DEST/$name")"
      if [ "$(echo "$top" | wc -l)" = 1 ] && [ -d "$DEST/$name/$top" ]; then
        mv "$DEST/$name/$top"/* "$DEST/$name/" && rmdir "$DEST/$name/$top"
      fi ;;
  esac
  rm -f "$file"
done
for d in llvm/bin cmake/bin ninja; do
  [ -d "$DEST/$d" ] || { echo "missing $DEST/$d" >&2; exit 1; }
  echo "$DEST/$d"
done
