# Almanac Studio

The app-making tool for the **Almanac** handheld: write a Lua app, press **F5**, and it
runs on a simulated Almanac in the same window: the device's own OS, apps and Lua, not
an imitation. Errors open the file at the line. Qt 6 Widgets, C++17.

![Studio running an app with an error marked](docs/studio.png)

## What it does (version 0.2)

- **Projects** are app packages: a folder named `<id>.pda` (`main.lua`,
  `manifest.json`, `icon.pbm`, more `.lua` modules). File ▸ New Project makes one from a
  template; File ▸ Open Example copies one of the SDK's examples into your projects
  folder (`~/Documents/Almanac Projects`).
- **Editor** with Lua highlighting, line numbers, and completion of the device API
  (`pda.` then the name: the list is read from the OS's Lua bindings at build time).
- **Run (F5)** saves, checks every `.lua` file with the device's own Lua compiler, copies
  the package onto the simulated device's card and starts it. **Restart** runs it again
  from the top; **Stop** (Shift+F5) closes it (its `stop()` runs, as on the device).
- **The device**: the mouse is the stylus; with the device focused, arrows, `H` (Home),
  `Tab` (Menu), `C`, `F`, `P` and `1`-`4` are its buttons. Choose the screen (the
  device's 4.4" mono, a 2.7" color panel, a larger 3.2" one) and black-and-white or color.
- **Console**: the app's `print()` output and errors (red; click one to open the file at
  the line). Untick "App output only" for the whole OS log. The command line under it
  takes any simulator command (`settime 2026-12-25T09:00`, `power battery 3500`,
  `power source usb`, `nfc tag ntag213`...: `os/sim/README.md`); the Device menu has the
  common ones.
- **Project menu:** *App Details* edits `manifest.json` (name, version, author, API,
  categories, screen) and warns about anything the device would cut off or refuse;
  *App Icon* draws `icon.pbm` (1-bit, up to 32 × 32: pencil, fill, move, invert, undo,
  previews as the launcher shows it; opening `icon.pbm` in the file list does the same);
  *Check Package* lists problems against the device's package rules (Run checks too, and
  stops on errors); *Install to Card* copies the app onto a mounted Almanac card (USB
  Sync or a card reader), keeping its saved data.
- The simulated device keeps its settings and data between runs, like a real one;
  Device ▸ Erase Device starts it fresh.

## Build

```bash
git submodule update --init os        # not recursive: the OS's own submodules aren't needed
cmake -S . -B build -G Ninja && cmake --build build
./build/almanac-studio [project.pda]
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

Needs Qt 6.2+ (qt6-base) and libpng. Linux for now; Windows and macOS need the
simulator's POSIX bits ported (`os/sim/fs_posix.c`, `boot.c`) and CI.

## The OS code

`os/` is the Almanac OS repository (a git submodule, pinned). Studio builds its
simulator as a library (`os/sim/simlib.h`, sources in `os/sim/simlib.cmake`) together
with the OS (`os/firmware/shared.cmake`). Changes to the simulator or the OS are made in
the OS repo, then the submodule is moved forward here.
