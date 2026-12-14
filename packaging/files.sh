#!/usr/bin/env bash
# Puts the files Studio reads while it runs (src/places.h) into the folder DEST: the SDK, its guide
# and examples with their pictures, the tools that build C and Rust apps, and Studio's own starters,
# lessons and plugins. Only what is committed.
#   packaging/files.sh DEST
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p "$1/os"
dest=$(cd "$1" && pwd)
git -C os archive HEAD LICENSE EXCEPTIONS.md sdk tests/ui sim/README.md \
    tools/pdabuild.sh tools/mkpdabin.py tools/pdaapi.py | tar -x -C "$dest/os"
git archive HEAD starters lessons plugins | tar -x -C "$dest"
# (an AppImage's copy of these is made again when this changes)
echo "$(git rev-parse HEAD) $(git -C os rev-parse HEAD)" > "$dest/made-from.txt"
