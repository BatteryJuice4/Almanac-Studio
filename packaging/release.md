The tool for making apps for the Almanac handheld, with the device itself simulated inside: write
Lua, draw screens, run, debug and test.

| System | File | |
|---|---|---|
| Windows 10 and 11 | `…-windows-setup.exe` | installs for you only, no administrator needed |
| | `…-windows.zip` | the same without installing: unzip, start `almanac-studio.exe` |
| macOS, Apple silicon | `…-macos-arm64.dmg` | open it, drag the app to Applications |
| Linux, x86-64, 2024 or later | `…-x86_64.AppImage` | make it executable, start it |

**The app is not signed**, so your system warns the first time.
Windows: **More info**, then **Run anyway**. macOS: open it once, then allow it in **System
Settings ▸ Privacy & Security ▸ Open Anyway**. `SHA256SUMS` has the files' checksums.

Apps in Lua need nothing else. For apps in C or Rust, **Help ▸ Build Tools** lists what to install.
