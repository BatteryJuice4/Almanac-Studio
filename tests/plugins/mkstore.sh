#!/bin/sh
# mkstore.sh — makes tests/plugins/store/, the signed store test_plugins.cpp serves, with
# the store's own tool (../Almanac-Store). A new key each time: only key.pub is kept.
#   ALMANAC_STORE=path/to/almanac-store tests/plugins/mkstore.sh
set -e
cd "$(dirname "$0")"
TOOL=${ALMANAC_STORE:-../../../Almanac-Store/target/debug/almanac-store}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
python3 - "$T" <<'PY'
import json, os, struct, sys, zipfile, zlib
t = sys.argv[1]
os.mkdir(t + "/src")
def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
ROWS = b"".join(b"\0" + (b"\x00\xff" * 12 if y // 4 % 2 else b"\x40" * 24) for y in range(24))
ICON = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 24, 24, 8, 0, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(ROWS)) + chunk(b"IEND", b""))
def pack(pid, name, version, permissions, main, helpers=None):
    m = {"id": pid, "name": name, "version": version, "author": "Robin", "studio_api": 1, "licence": "MIT",
         "description": f"{name}: a plugin for the tests.", "permissions": permissions}
    if helpers:
        m["helpers"] = helpers
    with zipfile.ZipFile(f"{t}/src/{pid}.{version}.zip", "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr(f"{pid}/plugin.json", json.dumps(m, indent=2))
        z.writestr(f"{pid}/main.lua", main)
        z.writestr(f"{pid}/README.md", f"# {name}\n\nSays its **version** when it starts. ![no](file:///etc/hostname)\n")
        z.writestr(f"{pid}/icon.png", ICON)
        if helpers:
            z.writestr(f"{pid}/helpers/run", "#!/bin/sh\n")
pack("marks", "Word Marks", "1.0.0", [], "studio.log('marks ' .. studio.plugin.version)\n")
pack("marks", "Word Marks", "1.1.0", ["helpers"], "studio.log('marks ' .. studio.plugin.version)\n",
     {"run": {"linux-x86_64": "helpers/run"}})
pack("tabs", "Tab Counter", "2.0.0", [], "studio.log('tabs')\n")
open(t + "/src/marks.changes.md", "w").write("Now with a *helper*.")
PY
"$TOOL" keygen "$T/key" >/dev/null
rm -rf store
"$TOOL" build "$T/src" store --key "$T/key" --name "Plugin Test Store" --date 2026-12-11
"$TOOL" verify store --pub "$T/key.pub"
