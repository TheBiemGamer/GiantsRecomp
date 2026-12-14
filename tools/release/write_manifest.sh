#!/bin/sh
# Writes release.json and SHA256SUMS for the release assets in a folder.
# Usage: tools/release/write_manifest.sh <version> <folder>
set -eu
VERSION="${1:?version}"
DIR="${2:?folder}"
cd "$DIR"
kit_linux="giantsrecomp-kit-$VERSION-linux-x64.tar.gz"
kit_windows="giantsrecomp-kit-$VERSION-windows-x64.zip"
entries=""
add() { [ -f "$2" ] && entries="$entries${entries:+, }\"$1\": \"$2\""; return 0; }
add linux-x64 "$kit_linux"; add windows-x64 "$kit_windows"
kits="$entries"; entries=""
add linux-x64 GiantsRecomp-Launcher-x86_64.AppImage; add windows-x64 GiantsRecomp-Launcher.exe
printf '{\n  "version": "%s",\n  "kits": { %s },\n  "launcher": { %s }\n}\n' "$VERSION" "$kits" "$entries" > release.json
sha256sum -- *.tar.gz *.zip *.AppImage *.exe release.json 2>/dev/null > SHA256SUMS || true
cat release.json
