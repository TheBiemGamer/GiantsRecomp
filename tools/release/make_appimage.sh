#!/bin/sh
# Packages the launcher as GiantsRecomp-Launcher-x86_64.AppImage.
# Usage: tools/release/make_appimage.sh [out-dir]
set -eu
cd "$(dirname "$0")/../.."
OUT="${1:-out/release}"
TOOLS=out/tools/appimage
mkdir -p "$OUT" "$TOOLS"

fetch() { # url sha256 dest
  if [ ! -f "$3" ] || ! echo "$2  $3" | sha256sum -c --quiet; then
    curl -fsSL -o "$3" "$1"
    echo "$2  $3" | sha256sum -c --quiet
  fi
}
fetch https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage \
  e8c1169c4af66c3184d7ee110713d4be04befe671fa358e2c1591ee840553b03 "$TOOLS/appimagetool"
fetch https://github.com/AppImage/type2-runtime/releases/download/continuous/runtime-x86_64 \
  617aa77314d57c8b8e4fae9c3f0b35af7b30d5529cb69e98f64f92510ed98a46 "$TOOLS/runtime-x86_64"
chmod +x "$TOOLS/appimagetool"

chrt -i 0 nice -n 19 cargo build --release --manifest-path launcher/Cargo.toml
APPDIR="$OUT/AppDir"
rm -rf "$APPDIR"
mkdir -p "$APPDIR/usr/bin"
cp launcher/target/release/giantsrecomp-launcher "$APPDIR/usr/bin/"
ln -s usr/bin/giantsrecomp-launcher "$APPDIR/AppRun"
cp launcher/packaging/giantsrecomp-launcher.desktop "$APPDIR/"
cp launcher/packaging/giantsrecomp-launcher.png "$APPDIR/"
ARCH=x86_64 APPIMAGE_EXTRACT_AND_RUN=1 "$TOOLS/appimagetool" --no-appstream --runtime-file "$TOOLS/runtime-x86_64" \
  "$APPDIR" "$OUT/GiantsRecomp-Launcher-x86_64.AppImage" >/dev/null
rm -rf "$APPDIR"
echo "$OUT/GiantsRecomp-Launcher-x86_64.AppImage"
