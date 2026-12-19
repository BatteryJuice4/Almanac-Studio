# Almanac Studio

The app-making tool for the **Almanac** handheld: write a Lua app, press **F5**, and it
runs on a simulated Almanac in the same window: the device's own OS, apps and Lua, not
an imitation. Errors open the file at the line. Qt 6 Widgets, C++17.

![Studio running an app with an error marked](docs/studio.png)

## What it does (version 0.8)

- **The window** is laid out like Godot's editor (2026-12-11): a dark theme (Light or the
  system's in File ▸ Preferences), and four **workspaces** switched at the top or with
  Ctrl+1-4: **Design** (forms), **Script** (code and Project Settings), **Device** (the
  simulated device large) and **Guide**. Run, Stop and the debugger's buttons are at the
  top right. Around the middle are **docks**: Files, Scene, Controls, Inspector, Output,
  Problems, Debugger and Device. Each can be moved, tabbed with another, floated or
  closed (View menu). Each workspace remembers its own arrangement; View ▸ Reset Layout
  puts it back.
- **Project Manager** at start (File ▸ Project Manager, Ctrl+Shift+Q): your recent
  projects with their icons, the examples (Copy and Edit), New Project and Open
  Folder, filtered by language (All, Lua, C, Rust; remembered) and by a search that also
  reads each example's description. The chosen example's pictures show beside the list
  (arrows go through them, mono or Color). They are the pictures the SDK's screenshot
  tests check while that app is open: the OS's `tests/ui` and `sdk/examples/tests`, and
  the Rust SDK's `tests/` (a Rust example with no test shows its Lua twin's).
  Preferences can open the last project instead. At first it asks whether Studio may look for a
  newer version once a week (it asks GitHub and sends nothing about you; also in Preferences). **Your First App** opens the guide at the
  chapter that makes a small app step by step, before any project is open.
- **Files** dock: icons by kind, and a right-click menu for New File, New Folder and New
  Form, Rename (F2), Delete (Del, to the trash), Copy Path and Show in Folder.
- **Problems** dock: shortly after you type, it lists Lua syntax errors (in the editors'
  text, saved or not), the package check, the open forms' problems and the last run's and
  build's errors. Click one to go to it. Lua's messages come with what they mean in plain
  words ("There is no titel. Did you mean pda.title?"), also in Output and the status bar.
- **Terminal** and **Device Shell** tabs beside Output and Problems: a shell on this
  computer started in the project's folder (New Shell Here starts another), and the
  simulated Almanac's own command line (its Terminal app's shell; Start Device turns the
  device on at its launcher). Copy and paste with Ctrl+Shift+C / V, scroll back with the
  wheel or Shift+Page Up. Linux and macOS; Windows not yet.
- **Project Settings** (Project menu): the app's details (manifest.json), its icon and
  its string files on one page, saved with Save or Save All.
- **Projects** are app packages: a folder named `<id>.pda` (`main.lua`,
  `manifest.json`, `icon.pbm`, more `.lua` modules). File ▸ New Project makes one in Lua,
  C or Rust, starting from an empty app, a list that is kept, a form made with the designer, or a
  small game (a drawing and a timer); File ▸ Open Example copies an example into your projects folder
  (`~/Documents/Almanac Projects`). Lua and C examples come from the OS's SDK; Rust
  examples from the Almanac Rust SDK your `cargo-pda` belongs to (its `examples/` and
  `tests/` apps, found with `cargo pda sdk`; the copy uses that SDK's `pda` crate, like
  `cargo pda new`). A Rust example named like a Lua one is copied as `<id>-rs.pda`.
- **C and Rust apps** (native code, the guide's "Native apps" chapter): File ▸ New
  Project ▸ Language. A C project comes from `os/sdk/templates/c` (CMake, `src/main.c`);
  a Rust one from the Almanac Rust SDK's `cargo pda new` (`Cargo.toml`, `src/lib.rs`).
  **Run** builds it for the simulator first (`os/tools/pdabuild.sh`: `app.so`), with the
  compiler's output in the console; the first error opens at its line (click any to go
  there). **Install to Card** builds `app.bin` for the device and copies only what the
  device needs (no sources or build folders). Needs CMake for C (and the Arm GNU
  toolchain for the device), and for Rust rustup with the `thumbv8m.main-none-eabihf`
  target and `cargo-pda` (`cargo install --path cargo-pda` in the Rust SDK). **Project ▸ Also
  Build for RISC-V Devices** puts code for those in the same package. Native apps
  run in a process of their own, so a crash doesn't take Studio along.

  ![A Rust app running](docs/rust.png)
- **Editor** with Lua, C and Rust highlighting, line numbers, and completion of the device API
  (`pda.` then the name: the list is read from the OS's Lua bindings at build time).
- **Code help for C and Rust** (2026-12-11): Studio runs a language server for the
  project, **clangd** for C and **rust-analyzer** for Rust (found on your PATH or in
  `~/.cargo/bin`; not part of Studio: install clangd with your system's clang package,
  rust-analyzer with `rustup component add rust-analyzer`). Completions as you type (three
  letters, or after `.`, `->`, `::`; Ctrl+Space any time; Enter takes the highlighted one),
  **F12** or Ctrl+click goes to a definition (the SDK's headers and crates open read-only),
  hovering shows a name's type and comment, and errors and warnings appear as you type:
  wavy lines in the editor and entries in Problems. clangd reads the build's
  `build/sim/compile_commands.json` (Studio's builds write it); before the first build it
  uses the SDK's headers. rust-analyzer's `cargo check` runs when a file is saved.
- **On every screen** (2026-12-11): Device ▸ On Every Screen... (Ctrl+E) shows the open
  form, or the app's first screen, side by side on each screen an Almanac may have, in
  mono and in color, and draws it again as you change the form. It lists cut text,
  controls that don't follow a bigger screen and controls that would overlap there; an
  open form's are in Problems too.
- **In every language** (2026-12-17): Device ▸ In Every Language... draws the app's first
  screen, as saved, once for each language in its manifest (that language first in the
  device's list), and lists each text the device cut short there: with "..." where it is
  wider than its place, or longer than the 63 bytes a control holds. The device tells
  (the simulator's `cuts` command, `os/sim/README.md`); `almanac-studio --draw-screen OUT
  --lang TAG` prints `cut X,Y WIDTH "TEXT"` lines.
- **Format and Rename** (2026-12-11): Edit ▸ Format Document (Ctrl+Shift+I) lays a Lua, C
  or Rust file out evenly, or each changed file as it is saved (Preferences). Edit ▸
  Rename... (F2) gives a variable, function or field another name everywhere it is, after
  showing the places. C needs clang-format and clangd, Rust rustfmt and rust-analyzer
  (Help ▸ Build Tools); Lua needs nothing.
- **Git** (2026-12-11): a dock beside Files with the project's changed files, Commit, Pull,
  Push and History. Changed files are colored in the Files dock, and changed lines are
  marked beside their numbers as you type. It runs your own `git`, with its settings and
  keys. A pull that conflicts can be fixed in the editor or canceled.
- **History** (2026-12-13; Lua apps): the latest 500 things the app did are kept, each with the
  screen and all its variables then. The bar under the device has a mark for each, taller where
  a variable changed and red where the app failed. Click or drag there, or use the History tab, to
  look back: what was called, what changed ("count: 2 → 3"), the picture and the values. The app
  itself isn't turned back.
- **Performance** (2026-12-11): a tab with the running app's memory as a live graph,
  and how long each tap, drag and timer would take on the device (processor, display,
  storage), even while the app runs at this computer's speed. Since 2026-12-18 it also estimates
  what the app costs the battery while on screen (processor, waiting, waking, display, web
  requests, radios, light) and how many days a charge would last, and points out what stands out:
  a timer waking the device many times a second, staying awake, many web requests.
- **Plugins** (2026-12-11): small Lua add-ons, each a folder. Drop one on
  the window and agree to what it asks for. Plugins add commands, panels, entries in
  Problems, project and file templates, groups of controls for the designer, and steps
  before Run or Install; with your permission they change project files, use the web or start
  helper programs. **Plugins ▸ Manage Plugins...** turns them on and off, installs and
  removes them; under **Browse** it gets them, and their updates, from the Almanac stores you
  add. Make your own with **File ▸ New
  Project ▸ A plugin for Almanac Studio**: Run loads it into the Studio you work in and again
  after each save, and its tests run with a pretend project and device. Five examples are in
  **File ▸ Open Example**. The guide's "Plugins for Almanac Studio" has every call;
  [docs/plugins.md](docs/plugins.md) says how plugins are built.
- **AI programs** (2026-12-11, `docs/ai.md`): File ▸ Preferences ▸ AI ▸ **Let AI
  programs use Studio**. Any AI program that speaks MCP (the Model Context Protocol) can
  then use Studio's tools: read and search the open project, Problems, the SDK guide,
  run and stop the app, take the device's screenshot, tap, draw strokes, press buttons,
  type, and send simulator commands. In the AI program, add an MCP server ("stdio") that
  runs `almanac-studio --mcp` (Preferences shows the full command, with Copy). Only from
  this computer, only while Studio runs; the status bar shows who is connected and the
  Output each tool used. They can also ask to change files and forms: **AI Changes** shows
  each change, old against new, to Accept, Decline (with a word to the AI) or Undo; for a
  project you can turn the asking off. They run the app's tests too. No AI program is
  favoured. The guide's page "Using an AI with Almanac Studio" has the details.
- **The AI panel** (2026-12-12, `docs/ai.md`): the **AI** tab beside Output, a chat about the
  open project with the same tools. Studio has no AI of its own: a plugin brings one. Two
  come as examples (File ▸ Open Example): **AI on This Computer** for a model you run
  yourself, **AI Service** for any service that offers "chat completions", with your own
  key. Changes wait for your Accept; the panel shows what was used, with a monthly limit;
  `.aiignore` keeps files from every AI. **Chats** can keep a project's conversations on this
  computer (off until you tick it) and opens an earlier one. **Ask AI...** is in the menus of Problems, failed
  checks and forms. Keys are kept in the system's
  password store: Credential Manager, the macOS keychain, or on Linux the keyring
  (needs `secret-tool`). The guide's page is "AIs for Studio's AI panel".
- **Small things** (2026-12-11): opening an example you copied before asks **Open My
  Copy** or **Copy Again**. Copy Again makes a fresh copy beside the first
  (`tally-2.pda`, named "Tally 2"). The form designer **zooms**: Fit, or 100-400% with
  the view scrolling (the box under the form, Ctrl+wheel, Ctrl+= / Ctrl+-, Ctrl+0 for
  Fit; remembered). The Device dock's picture button, or Device ▸ Save a Screenshot
  (Ctrl+Shift+S), saves the screen as `screenshots/<id>-<time>.png` in the project and
  copies it. Screenshots, like tests, are never installed or packed.
- **Build Tools** (Help ▸ Build Tools..., 2026-12-11): each tool C and Rust apps use
  (CMake, a C compiler, Ninja, the Arm GNU Toolchain, clangd, Rust from rustup, its device
  target, the Almanac Rust SDK's cargo-pda, rust-analyzer), checked by running it. A
  found tool shows its version and place. A missing one shows the command that installs
  it on this system (Arch, Debian/Ubuntu, Fedora, macOS, Windows), with Copy. A build
  that stops for a missing tool points here.
- **Finding** (2026-12-11): **Find** (Ctrl+F) and **Replace** (Ctrl+H) in the open file,
  on a bar under the editor. Every match is highlighted, F3 / Shift+F3 go to the next and
  the one before, and the bar counts them ("2 of 7"). Switches: match case, whole words,
  regular expression (`\1` in a replacement is the first group). Replace All is one Undo
  step. **Find in Files** (Ctrl+Shift+F) is the Search tab: every match in the project's
  text files, grouped by file (open files as they are in the editor, saved or not, and no
  `build/` or `target/`). Click one to go to it; Replace All works in every file found.
  **Go to Line** (Ctrl+G). The **command palette** (Ctrl+Shift+P) runs any menu command
  when you type part of its name. **Go to File** (Ctrl+P) opens a project file the same
  way, and `:` and a number in it go to that line.
- **Your First App** (on the start page; Help ▸ First App Lesson) makes a small counting app with
  you in nine steps. The Lesson panel says what to write, ticks off what is done as you type,
  run and tap, and can do a step for you. It goes on where you left it.
- **Tests** (2026-12-11): the Tests tab records a test while you use the app. **Record**
  asks for a name, then starts the app on a fresh device. What you do is written down as
  the SDK's test script (`tap`, `stroke`, `down`/`up` for a hold, `key`, a `wait` for a
  pause of a second or more), and **Check Screen** (Ctrl+K) marks where the screen is
  compared. Stop Recording saves `tests/<name>.txt`, then plays it back to make its
  pictures in `tests/ref/`. **Run** (Ctrl+F5 runs them all) plays each script on a fresh
  device in a separate Studio process with no window (`almanac-studio --run-test
  tests/NAME.txt`, the same code as `pda-sim --headless --script`; C and Rust apps are
  built first). A failed check opens the test's picture, what the run saw, and the
  pixels that differ, the part that changed boxed in red; the view can also slide between
  the two, blink them, or enlarge the change, and Previous / Next go through every failed
  picture. **Use the New Picture** keeps the new one when the app is right, **Use All New
  Pictures** every one.
  Studio never installs or packs `tests/`. The script and its pictures also work with
  pda-sim (the guide's "Testing your app"). Each run also measures what every step would
  cost on the device and compares it with `tests/ref/<name>.speed`: a step that takes
  clearly longer than it did, twice in a row, is listed with a warning ("3.1 times as
  long"), and the test still passes. Right-click, **Keep the New Speed**, if it is meant to be so.
- **Run (F5)** saves, checks every `.lua` file with the device's own Lua compiler, copies
  the package onto the simulated device's card and starts it. **Restart** runs it again
  from the top; **Stop** (Shift+F5) closes it (its `stop()` runs, as on the device).
- **The device**: the mouse is the stylus; with the device focused, arrows, `H` (Home),
  `Tab` (Menu), `C`, `F`, `P` and `1`-`4` are its buttons. Choose the screen (the
  device's 4.4" mono, a 2.7" color panel, a larger 3.2" one) and black-and-white or color.
- **Debugger** (Lua; C and Rust with `gdb`, on Linux, since 2026-12-11): click in a code file's line numbers (or F9) to set a breakpoint. When the
  app reaches it, the device stops; the editor shows the line, and the Debugger tab shows
  the calls that led there and each one's variables (locals, then the enclosing
  functions' in grey). **F8** continues, **F10** steps over, **F11** steps in,
  **Shift+F11** steps out; **Pause** stops at the next line the app runs. Breakpoints
  move with your edits and are kept per project.

  ![Stopped at a breakpoint](docs/debugger.png)
- **Guide** (Help ▸ Guide, Ctrl+F1): the SDK guide, *Making Apps for Almanac*, in a tab,
  read straight from `os/sdk/docs` (no mdBook or browser needed), with its screenshots,
  contents, links and find. **F1** on a `pda.*` or `app.*` name in the editor opens its
  description in the reference.

  ![The guide in Studio](docs/guide.png)
- **Console**: the app's `print()` output and errors (red; click one to open the file at
  the line). Untick "App output only" for the whole OS log. The command line under it
  takes any simulator command (`settime 2026-12-25T09:00`, `power battery 3700`,
  `power source usb`, `nfc tag ntag213`...: `os/sim/README.md`); the Device menu has the
  common ones.
- **Form designer** (Project ▸ New Form, or open a file in `forms/`): choose a control
  from the palette and click to place it; drag to move, drag the handles to size, arrows
  nudge. Shift+click, a box dragged around them, or Ctrl+A chooses several: they move,
  copy and delete together, and line up with the one chosen last (left, centre, right,
  top, middle, bottom, same width or height, spread evenly; buttons in the fields panel or
  a right-click menu). Set each control's name, id, fields, tab and which screen edges it follows (for
  apps with `"screen": "any"`). An **Image** control has a Draw button that opens the
  bitmap editor (1 bit, up to 160 × 160); its bits are written into the form as hex. The canvas is the device itself drawing the form (a
  preview app on the simulated device), so what you see is what the app shows.

  A form is kept in `forms/<name>.form` (Studio's design file, never installed), and
  saving it writes the app's code in the project's language: Lua `forms/<name>.lua`, C
  `src/forms/<name>.c` and `.h` (added to `CMakeLists.txt`), Rust `src/forms/<name>.rs`
  (with `src/forms/mod.rs` and `mod forms;` in `lib.rs`). The code makes the controls with
  the same calls in each language, and has a **dispatcher** that calls a handler for each
  control's event. **Double-click a control** (or the Inspector's Events ▸ Go to Code) to
  open its handler in `main.lua`, `src/main.c` or `src/lib.rs`, added if it isn't there:

  ```lua
  local form = require("forms.main")
  function app.start() form.create(app) end
  function app.control(id, value, col) if form.control(app, id, value, col) then return end end
  function app.save_tapped() ... end            -- SAVE, a button
  ```
  ```c
  #include "forms/main.h"     /* main_form_create() in start(), main_form_control() for */
  void on_save_tapped(void) { ... }            /* PDA_EVT_CONTROL; MAIN_SAVE is its id  */
  ```
  ```rust
  // forms::main::create::<App>()? in start, forms::main::control(self, id, value) in event
  impl forms::main::Events for App {
      fn save_tapped(&mut self) { ... }
  }
  ```

  Handlers you leave out do nothing (C gets weak empty ones, Rust default methods). A
  handler's name is `<control>_<tapped|changed|chosen|...>` unless you give another in
  Events. Studio rewrites the form's code each time it is saved, so keep yours in the
  app's own files (Project ▸ Form's Code shows what it writes). Forms made before the
  design file open from their `.lua` and gain a `.form` when saved.

  ![The form designer](docs/designer.png)
- **Project menu:** *App Details* (a section of Project Settings) edits `manifest.json` (name, version, author, API,
  categories, screen, network, the device's parts it needs or can use, languages and the app's name in each) and warns about anything the device would cut off or refuse;
  *App Icon* (another section) draws `icon.pbm` (1-bit, up to 32 × 32: pencil, fill, move, invert, undo,
  previews as the launcher shows it; opening `icon.pbm` in the file list does the same);
  *Check Package* lists problems against the device's package rules (Run checks too, and
  stops on errors; a manifest's `"settings"` page, revision 19, is read by the device's
  own parser, and manifests may be up to 4 KB; Lua that calls `pda.fetch` or
  `pda.connect` without `"net": true`, revision 29, is a warning, and so are the record
  calls without `"records": true`, revision 31, and reading the GPS tracks without
  `"tracks": true`, revision 32, `pda.location` without `"uses"`, revision 37, and string files that miss
  texts, revision 33);
  *Add String Files* writes `lang/<tag>.txt` for each language in App Details'
  *Languages* (the default one with every key the code passes to `pda.tr`, the others
  with its lines to translate); *Install to Card* copies the app onto a mounted Almanac card (USB
  Sync or a card reader), keeping its saved data.
- **Studio in other languages**: Spanish, French, German, Japanese, Italian, Portuguese (Brazil), Polish,
  Ukrainian and Greek, as the device has (Preferences ▸ Language; the computer's own by default). First
  versions: menus, buttons, labels and short messages are translated; longer explanations show in English. Translations go in
  `i18n/strings.tsv`, then `tools/translate.py`.
- The **Map** dock (beside Files) shows the app at a glance, read from its files: each form's
  controls and the handler each calls (marked when not written yet), each file's functions, every
  `pda` call with how often it is made and the manifest permission it needs (red when App Details
  lacks it), and the file names it reads and writes. Double-click a row to open its line
  (`projectmap.cpp`).
- A simulator command typed under Output that fails says why there, in red (the device's log, tag
  `command`), with a pointer to Help ▸ Simulator Commands for an unknown one.
- The **Card** dock (a tab beside Files) shows the simulated device's card, `PDA/`, as apps write
  to it: App's Folder (`PDA/appdata/<id>/`), text files read and changed in place, pictures shown,
  files added from the computer or dropped on a folder, new folders, Delete (`cardpanel.cpp`).
- **Run ▸ Reload Keeping State** (Ctrl+Shift+F5) restarts the app with the code as it is now and
  brings it back to the same screen: its own data (`PDA/appdata/<id>/`) and the device's settings
  put back as they were when the run began, then the run's taps, drags and buttons played again
  with long pauses shortened (`runjournal.cpp`). The card's records are not put back.
- The simulated device keeps its settings and data between runs, like a real one;
  Device ▸ Fill the Card puts 2,000 contacts, 3,000 events, 500 memos and 800 to-dos on it, all
  made up, to see how an app copes with years of records.
  Device ▸ Pretend Web... answers web addresses the app asks for from files in the project
  (`tests/pretend.txt`, answers in `tests/pretend/`: lines a test script takes too), with a
  status such as 503 and `*` for everything under an address: the app tried offline, with an
  error, or with a rare answer.
  Device ▸ Erase Device starts it fresh. Device ▸ Languages... opens its Language
  screen, to see the app in another of its languages at the next Run.
- **Project ▸ Make Package File...** writes the app as one `.pda` file
  (`<id>.<version>.pda`: the files the device needs, zipped; native apps are built for
  the device first; `os/docs/store.md`). Copied into a card's `PDA/apps/` it installs
  itself; it is also what the app store takes.
- **Project ▸ Preview Store Page** shows the app in the simulated device's own Store before
  publishing: a one-app store made as the server makes one (`storepreview.cpp`; the list signed
  by `simlib_sign` with Studio's throwaway key), served at `https://www.test/studio-preview/` and
  added as the source "Studio Preview" with its list already fetched; tap the app for its page.
  The notes and what's new are the files Publish uses (below).
- **Project ▸ Publish to Store...** publishes the app (or the plugin) to an Almanac app store (the
  server in `../Almanac-Store`): the store's address, an API token made on the store's
  website (Your account ▸ Make a token; Studio remembers it only if asked, in its
  settings), and the notes the store shows, kept in `<id>.md` **beside** the project
  folder (not packed into the app): the first paragraph is the summary, the rest the
  description in Markdown; and **What's new** in this version, kept in
  `<id>.<version>.changes.md` beside it too (the store shows it with the update; the same
  file `almanac-store build` reads). Check asks the store who the token publishes as. Publish runs
  Check Package, makes the package file (building native apps for the device first) and
  uploads it; the store's answer, or its reason for refusing, goes to the console.
- **Device ▸ Speed** runs the app as slowly as a real device (`os/docs/speed.md`): Like
  Almanac Rev 1, Rev 0 or the Pico Plus 2 W test board, or Other Device Profile... (a
  profile file for a later device); As Fast as This Computer turns it off. The choice is
  kept, the status bar shows it, How Slow? prints the estimate in the console. The
  RP2350's figure is an estimate until it is measured on a board.

## Download

Each build on GitHub (Actions ▸ build ▸ Artifacts) has an AppImage for Linux, an installer and a zip
for Windows, and a disk image for macOS; a version tag (`v0.8.0`) puts them on a draft release. They
aren't signed, so Windows and macOS warn the first time (`packaging/release.md`). Apps in Lua need
nothing else; C and Rust need the tools in Help ▸ Build Tools.

`packaging/` makes them from a finished build: `appimage.sh`, `windows.sh`, `macos.sh` (`BUILD OUT`).
`files.sh` gathers what Studio reads while it runs, the OS's SDK, guide and examples among it, into
the package's share folder, where `src/places.cpp` finds it; built from source, Studio reads this
checkout. An AppImage copies those files to `~/.local/share/Almanac/Almanac Studio/files`, since it is mounted
at another place each time.

## Build

```bash
git submodule update --init os        # not recursive: of the OS's own submodules only
git -C os submodule update --init third_party/sht4x-driver third_party/bme280-driver third_party/scd4x-driver   # the sensor drivers are needed
git -C os submodule update --init --depth 1 third_party/libssh2 third_party/minimp3 third_party/opus   # SSH, MP3 and Opus on the simulated device (without them it builds too)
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

## Licence

GNU GPL version 3 or later ([LICENSE](LICENSE)): you may use, change, share and sell it, and who
passes on a changed version shares its source under the same licence. [EXCEPTIONS.md](EXCEPTIONS.md)
adds two permissions: it may be linked with the Pico's Bluetooth and Wi-Fi libraries, and
**apps and plugins you make with it may have any licence**, also closed or paid ones.
Contributions come under the same terms.
Qt is used under the LGPL version 3.
