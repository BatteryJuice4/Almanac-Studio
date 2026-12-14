#!/usr/bin/env bash
# Makes the macOS download from a finished build: packaging/macos.sh BUILD OUT
# (The build makes plain programs; the app's folder is put together here.)
set -euo pipefail
cd "$(dirname "$0")/.."
build=$1 out=$2
version=$(sed -n 's/^project(almanac_studio VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
qt=$(brew --prefix qtbase)
app="$build/Almanac Studio.app"
rm -rf "$app" "$build/dmg"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp "$build"/almanac-{studio,device} "$app/Contents/MacOS/"
cp assets/icon.icns "$app/Contents/Resources/"
sed "s/@VERSION@/$version/" packaging/Info.plist.in > "$app/Contents/Info.plist"
packaging/files.sh "$app/Contents/Resources/almanac-studio"
# (-libpath: for libraries that ask for their own neighbours, such as brotli's)
"$qt/bin/macdeployqt" "$app" "-executable=$app/Contents/MacOS/almanac-device" "-libpath=$(brew --prefix)/lib"
notes="$app/Contents/Resources/licenses"
packaging/notices.sh "$notes" "$("$qt/bin/qmake" -query QT_VERSION)"
# The licence of every Homebrew package a library came from.
for p in qtbase libpng $(brew deps qtbase); do
    for f in "$(brew --prefix "$p")"/{LICENSE*,COPYING*,LICENCE*}; do
        [ -f "$f" ] && mkdir -p "$notes/$p" && cp "$f" "$notes/$p/"
    done
done || true
# Not signed by a known developer, but whole: without this macOS calls it damaged.
codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"
mkdir -p "$out" "$build/dmg"
cp -R "$app" "$build/dmg/"
ln -sfn /Applications "$build/dmg/Applications"
hdiutil create -volname "Almanac Studio" -srcfolder "$build/dmg" -ov -format UDZO \
    "$out/Almanac-Studio-$version-macos-$(uname -m).dmg"
