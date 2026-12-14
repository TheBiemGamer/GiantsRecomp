#!/bin/sh
# Builds the release kit the launcher compiles the game from: the installed ReXGlue SDK, the prebuilt
# app and portal libraries, and the sources that include generated headers. No game data, no generated code.
# Usage: tools/release/make_kit.sh <version> [out-dir]
set -eu
if [ -z "${BUILD_LOWPRIO:-}" ]; then
  BUILD_LOWPRIO=1 exec chrt -i 0 nice -n 19 "$0" "$@"
fi
cd "$(dirname "$0")/../.."
VERSION="${1:?version}"
OUT="${2:-out/kit}"
B="${B:-out/build/kit}"
JOBS="${JOBS:-6}"
case "$(uname -s)" in Linux) TARGET=linux-x64 ;; *) echo "make_kit.sh runs on Linux; see out/reports/LAUNCH1-design.md for Windows" >&2; exit 1 ;; esac
export CCACHE_DIR="${CCACHE_DIR:-$HOME/.cache/ccache}"

SB="${SB:-out/build/kit-sdk}"
FLAGS="-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
  -DCMAKE_C_FLAGS=-march=x86-64-v2 -DCMAKE_CXX_FLAGS=-march=x86-64-v2
  -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache
  -DCMAKE_DISABLE_PRECOMPILE_HEADERS=ON -DREXGLUE_ENABLE_FIDELITYFX=OFF"
# The app and portal libraries: built inside the game project, against the same SDK sources.
# shellcheck disable=SC2086
cmake -S . -B "$B" $FLAGS -DGIANTSRECOMP_KIT=ON >/dev/null
cmake --build "$B" -j "$JOBS" --target giantsrecomp_app giantsrecomp_verify skylanders_portal_rex skylanders_portal_core
# The SDK has install rules only as a top-level project, so it gets its own build with the same options.
# shellcheck disable=SC2086
cmake -S thirdparty/rexglue-sdk -B "$SB" $FLAGS >/dev/null
cmake --build "$SB" -j "$JOBS"

mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"
STAGE="$OUT/giantsrecomp-kit"
rm -rf "$STAGE"
mkdir -p "$STAGE/lib" "$STAGE/src/app" "$STAGE/portal" "$STAGE/generated"
# The SDK's install also registers itself in ~/.cmake/packages; a throwaway HOME keeps that out.
TMPHOME="$(mktemp -d)"
HOME="$TMPHOME" cmake --install "$SB" --prefix "$STAGE/sdk" >/dev/null
rm -rf "$TMPHOME"
for lib in giantsrecomp_app giantsrecomp_verify skylanders_portal_rex skylanders_portal_core hidapi-libusb; do
  f="$(find "$B" -name "lib$lib.a" -print -quit)"
  [ -n "$f" ] || { echo "missing lib$lib.a" >&2; exit 1; }
  cp "$f" "$STAGE/lib/"
done
cp player/CMakeLists.txt "$STAGE/CMakeLists.txt"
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

ARCHIVE="$OUT/giantsrecomp-kit-$VERSION-$TARGET.tar.gz"
tar -C "$OUT" -czf "$ARCHIVE" giantsrecomp-kit
echo "$ARCHIVE"
