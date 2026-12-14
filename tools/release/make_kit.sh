#!/bin/sh
# Builds the release kit the launcher compiles the game from: the installed ReXGlue SDK, the prebuilt
# app and portal libraries, and the sources that include generated headers. No game data, no generated code.
# Runs on Linux, and on Windows in Git Bash with clang targeting MSVC (Visual Studio Build Tools installed).
# Usage: tools/release/make_kit.sh <version> [out-dir]
#   KIT_SRC  game source tree to build (default: this checkout); player/CMakeLists.txt always comes from this checkout
#   CC, CXX  compilers (default: clang, clang++)
set -eu
case "$(uname -s)" in
  Linux) TARGET=linux-x64 ;;
  MINGW*|MSYS*|CYGWIN*) TARGET=windows-x64 ;;
  *) echo "make_kit.sh runs on Linux or Windows (Git Bash)" >&2; exit 1 ;;
esac
if [ "$TARGET" = linux-x64 ] && [ -z "${BUILD_LOWPRIO:-}" ]; then
  BUILD_LOWPRIO=1 exec chrt -i 0 nice -n 19 "$0" "$@"
fi
REL="$(cd "$(dirname "$0")/../.." && pwd)"
VERSION="${1:?version}"
OUT="${2:-out/kit}"
mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"
cd "${KIT_SRC:-$REL}"
B="${B:-out/build/kit}"
SB="${SB:-out/build/kit-sdk}"
JOBS="${JOBS:-6}"

LAUNCHER=""
if command -v ccache >/dev/null 2>&1; then
  export CCACHE_DIR="${CCACHE_DIR:-$HOME/.cache/ccache}"
  LAUNCHER="-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache"
fi
FLAGS="-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=${CC:-clang} -DCMAKE_CXX_COMPILER=${CXX:-clang++}
  -DCMAKE_C_FLAGS=-march=x86-64-v2 -DCMAKE_CXX_FLAGS=-march=x86-64-v2 $LAUNCHER
  -DCMAKE_DISABLE_PRECOMPILE_HEADERS=ON -DREXGLUE_ENABLE_FIDELITYFX=OFF"
# The app and portal libraries: built inside the game project, against the same SDK sources.
# shellcheck disable=SC2086
cmake -S . -B "$B" $FLAGS -DGIANTSRECOMP_KIT=ON >/dev/null
cmake --build "$B" -j "$JOBS" --target giantsrecomp_app giantsrecomp_verify skylanders_portal_rex skylanders_portal_core
# The SDK has install rules only as a top-level project, so it gets its own build with the same options.
# shellcheck disable=SC2086
cmake -S thirdparty/rexglue-sdk -B "$SB" $FLAGS >/dev/null
cmake --build "$SB" -j "$JOBS"

STAGE="$OUT/giantsrecomp-kit"
rm -rf "$STAGE"
mkdir -p "$STAGE/lib" "$STAGE/src/app" "$STAGE/portal" "$STAGE/generated"
# The SDK's install also registers itself in ~/.cmake/packages; a throwaway HOME keeps that out.
TMPHOME="$(mktemp -d)"
HOME="$TMPHOME" cmake --install "$SB" --prefix "$STAGE/sdk" >/dev/null
rm -rf "$TMPHOME"
if [ "$TARGET" = windows-x64 ]; then
  LIBS="giantsrecomp_app.lib giantsrecomp_verify.lib skylanders_portal_rex.lib skylanders_portal_core.lib hidapi.lib"
else
  LIBS="libgiantsrecomp_app.a libgiantsrecomp_verify.a libskylanders_portal_rex.a libskylanders_portal_core.a libhidapi-libusb.a"
fi
for lib in $LIBS; do
  f="$(find "$B" -name "$lib" -print -quit)"
  [ -n "$f" ] || { echo "missing $lib" >&2; exit 1; }
  cp "$f" "$STAGE/lib/"
done
cp "$REL/player/CMakeLists.txt" "$STAGE/CMakeLists.txt"
cp giantsrecomp_manifest.toml giantsrecomp.toml.example "$STAGE/"
cp docs/game/default.xex.sha256 "$STAGE/"
cp -r config data "$STAGE/"
cp generated/rexglue.cmake "$STAGE/generated/"
cp src/main.cpp "$STAGE/src/"
cp src/app/giantsrecomp_app.cpp "$STAGE/src/app/"
(cd src && find . -name '*.h' -exec cp --parents {} "$STAGE/src/" \;)
(cd thirdparty/skylanders-portal/src && find . -name '*.h' -exec cp --parents {} "$STAGE/portal/" \;)
cp thirdparty/skylanders-portal/thirdparty/hidapi/hidapi/hidapi.h "$STAGE/portal/"
printf 'version = "%s"\ntarget = "%s"\ncommit = "%s"\n' "$VERSION" "$TARGET" "$(git rev-parse HEAD)" > "$STAGE/kit.toml"

if [ "$TARGET" = windows-x64 ]; then
  ARCHIVE="$OUT/giantsrecomp-kit-$VERSION-$TARGET.zip"
  rm -f "$ARCHIVE"
  (cd "$OUT" && 7z a -tzip -mx=6 "$ARCHIVE" giantsrecomp-kit >/dev/null)
else
  ARCHIVE="$OUT/giantsrecomp-kit-$VERSION-$TARGET.tar.gz"
  tar -C "$OUT" -czf "$ARCHIVE" giantsrecomp-kit
fi
echo "$ARCHIVE"
