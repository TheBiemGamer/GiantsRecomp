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
# Fixed releases, not "continuous": continuous assets change and would fail the checksum.
fetch https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage \
  ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0 "$TOOLS/appimagetool"
fetch https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
  2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d "$TOOLS/runtime-x86_64"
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
