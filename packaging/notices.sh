#!/usr/bin/env bash
# Puts the licence texts that go with every download into the folder DEST:
#   packaging/notices.sh DEST [QT_VERSION]
# Ours, Qt's (LGPL) and those of the code built in. The notices of Qt's own libraries are
# added by each system's packaging, from where that system keeps them.
set -euo pipefail
cd "$(dirname "$0")/.."
dest=$1 qt=${2:-}
tp=os/third_party
mkdir -p "$dest"
cp LICENSE "$dest/GPL-3.0.txt"
cp EXCEPTIONS.md packaging/LGPL-3.0.txt "$dest/"
cp $tp/lua/LICENSE "$dest/Lua.txt"
cp $tp/fatfs/LICENSE.txt "$dest/FatFs.txt"
sed '/^#include/,$d' $tp/tjpgd/tjpgd.c > "$dest/TJpgDec.txt"
cp $tp/libssh2/COPYING "$dest/libssh2.txt"
cp os/assets/words/SCOWL-Copyright.txt "$dest/SCOWL.txt"
cp $tp/opus/COPYING "$dest/Opus.txt"
cp $tp/minimp3/LICENSE "$dest/minimp3.txt"
cp os/assets/fonts/ja/LICENSE-mplus.txt "$dest/Mplus-fonts.txt"
cp os/assets/fonts/ja/LICENSE-shinonome.txt "$dest/Shinonome-fonts.txt"
for d in sht4x bme280 scd4x; do
    cp $tp/$d-driver/LICENSE "$dest/$d-driver.txt"
done
cat > "$dest/README.txt" <<END
Almanac Studio
==============

Free software under the GNU General Public License, version 3 or later (GPL-3.0.txt), with the
permissions in EXCEPTIONS.md: the apps and plugins you make with it are yours, under any licence.
It comes with no warranty.

It uses Qt${qt:+ $qt} under the GNU Lesser General Public License, version 3 (LGPL-3.0.txt, which
adds to GPL-3.0.txt). Qt is (C) The Qt Company Ltd. and other contributors. It is not changed,
and it is kept as separate library files, which you may replace by your own build of Qt. Its
source: https://download.qt.io/archive/qt/

It also uses libpng (http://www.libpng.org/pub/png/src/libpng-LICENSE.txt). Built in, each under
the terms in its file here: Lua, FatFs, TJpgDec, libssh2, Opus, minimp3, the SCOWL word lists,
the M+ and Shinonome fonts (Japanese), and Almanac's own sensor drivers (sht4x, bme280, scd4x).
END
