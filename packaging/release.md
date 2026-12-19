The tool for making apps for the Almanac handheld, with the device itself simulated inside: write
Lua, draw screens, run, debug and test.

**New in 0.8**

- **Studio in nine more languages:** Spanish, French, German, Japanese, Italian, Portuguese,
  Polish, Ukrainian and Greek in Preferences ▸ Language. First translations: corrections are welcome.
- **The simulated device is up to date:** reminders and background runs, opening things in other
  apps, glance cards, sounds and music, Bluetooth, and new controls (grids, day timelines, chips, steps,
  folding sections, checked fields, date ranges, rich text), up to `pda.h` revision 64.
- **Reload Keeping State** puts your new code in and comes back to the same screen.
- **Pretend Web** answers web addresses from files in the project, so an app that uses the network
  can be tried and tested without it.
- **In Every Language...** shows the app's first screen in each of its languages and lists cut text.
- **Battery cost** beside the speed figures; the **App Log**; the **Card** and **Map** docks; failed
  screen tests compared by sliding, blinking or enlarging what changed; a preview of the app's Store page.
- **Device** menu: Press the Power Button, Skip Ahead, Hand to the Device.

Nothing in the project formats changed. The window's docks start in their new places once.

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
