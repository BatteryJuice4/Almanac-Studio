# CLAUDE.md — Almanac Studio

The app-making tool for the **Almanac** handheld (a DIY PDA in the Palm IIIxe spirit;
"Almanac" is a placeholder product name): like GB Studio or an IDE for this device.
Qt 6 Widgets, C++17, Linux first, later Windows and macOS. Its own repository (user,
2026-11-26), like Almanac Desktop; never put Studio code in the OS repo.

The device OS lives in its own repository, included here as the git submodule `os/`,
pinned to a commit. Its `os/CLAUDE.md` is the project-wide plan (roadmap **Phase 14** is
this app) and holds the rules on file formats, licensing and trademarks that apply here.

---

## Build and test

```bash
git submodule update --init os
git -C os submodule update --init third_party/sht4x-driver third_party/bme280-driver third_party/scd4x-driver
git -C os submodule update --init --depth 1 third_party/libssh2 third_party/minimp3 third_party/opus  # SSH, MP3, Opus: in every download
cmake -S . -B build -G Ninja && cmake --build build
./build/almanac-studio [PROJECT.pda] [--run] [--panel ls044|jdi027|ls032]
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
# Without a screen: the window after a run, as a PNG (taps optional)
QT_QPA_PLATFORM=offscreen ./build/almanac-studio P.pda --run --screenshot out.png --wait 2500 --tap 120,110
```

Studio keeps the simulated device in `QStandardPaths::AppLocalDataLocation/device`; for
screenshots and experiments, point `XDG_DATA_HOME`, `XDG_CONFIG_HOME` and `HOME` at a
scratch folder so the user's own device and settings are untouched. The project drive is
nearly full: check free space before installing anything large.

## Rules

1. **Apps run on the device's own code.** The simulator is the OS repo's library
   (`os/sim/simlib.h`), and syntax checks use the device's Lua (`os/third_party/lua`).
   Never a second implementation of anything the device does.
2. **Never edit files under `os/` here.** Simulator or OS changes are made in the OS repo,
   committed there, then the submodule is moved forward (`git -C os pull`, build, test,
   `git add os`). For trying an OS change first: `-DALMANAC_OS_DIR=<checkout>`.
3. **Projects are plain `.pda` packages**; nothing Studio-specific goes in them without
   asking the user. Forms are plain Lua modules that the designer writes (marked
   `-- almanac-studio-form 1`); changing what it writes is a file-format change: ask
   first. Studio's `studio-form` preview package lives only on its own simulated device.
4. **Native apps are built by the SDKs' own tools** (`os/tools/pdabuild.sh`, which runs
   CMake or `cargo pda`); Studio never compiles or links them itself. Rust needs rustup's
   toolchain: `nativebuild.cpp` puts `~/.cargo/bin` first on PATH (a distribution's Rust
   has no device target).
5. **One simulated device per process** (the OS has global state): one `SimDevice`.
6. Qt is **LGPLv3**: link it dynamically; any new Qt module or library is recorded in
   `os/docs/third-party.md` and `os/docs/licensing.md` (via the OS repo).
7. Look at a screenshot (`--screenshot`) of any new window or dialog before calling it done.
8. Small commits that build and pass `ctest`. End commit messages with the
   Co-Authored-By line the session asks for.
9. Style: the repo's `.clang-format` (4-space indent); classes `CamelCase`, members
   `name_`; user-facing text in plain, short sentences, wrapped in `tr()`.

## Layout

```
src/        project (packages, install; Lua, C, Rust), nativebuild (builds C/Rust apps with
            os/tools/pdabuild.sh), codehighlighter (C, Rust), luacheck (device Lua), simdevice (the embedded
            simulator on a thread), simview (its screen), codeeditor + luahighlighter,
            consoleview, pbmicon + iconeditor, manifest + manifestdialog, packagecheck,
            langfiles (string files lang/<tag>.txt, read with os/lang.c),
            form (model, Lua out and in) + formdesigner (palette, canvas, fields),
            theme (palettes, style sheet, icons drawn in code),
            terminalview (a terminal drawn from os/vt.c) + ptyshell (forkpty) for the
            Terminal dock, the Device Shell dock through SimDevice::shell (simlib_shell),
            examples (Lua/C from os/sdk/examples, Rust from `cargo pda sdk`'s examples/
            and tests/; copies made standalone; $ALMANAC_RUST_SDK overrides),
            mainwindow, main (command line, --screenshot, --show icon|details, --theme,
            --example FOLDER)
tests/      test_project (template, ids, install, syntax, error locations),
            test_package (icons, manifests, package check), test_form (Lua round trip),
            test_designer (the designer driven by mouse and keys),
            test_device (runs Tally, a failing app, a generated form; the debugger),
            test_guide (the guide's pages, pictures, call lookup, F1),
            test_native (C and Rust projects: template, build, errors, install, run;
            the Rust part needs cargo-pda), test_settings (Project Settings),
            test_examples (the examples list, Rust copies, the language filter)
packaging/  the downloads for three systems, as Almanac Desktop's; files.sh: what goes beside Studio.
            A file read at run time must be committed, listed there, and found through
            `osDir()` / `studioDir()` (src/places.h), never through the build's path
assets/     the icon (icon.svg; tools/mkicons.py makes the others)
os/         the Almanac OS repo (submodule, pinned)
```

## UI redesign, Godot-like (user, 2026-12-11) — done

User's choices (2026-12-11):
- **Workspaces:** a switcher at the top (Design, Script, Device, Guide) changes the big
  middle area; Run / Stop / Pause at the top right, as in Godot.
- **Docks:** real Qt dock widgets the user can move, tab together, float and hide, the
  layout saved (`QSettings`) per workspace, View ▸ Reset Layout. Docks: Files, Scene (the
  open form's controls as a tree), Inspector (the selected control's fields), Device,
  Output (console), Debugger, Problems.
- **Theme:** its own dark theme like Godot's (flat icon toolbars), Light as a choice in
  Preferences.
- **Also this round:** a Files dock with a real tree (icons, folders, right-click New /
  Rename / Delete / Show in Folder); a Problems dock (Check Package and Lua syntax results
  listed live, clickable) instead of the dialog; a Project Settings page (App Details,
  icon, languages together) instead of separate dialogs; a Project Manager start screen
  (recent projects, New, Open, the examples).

Build order (one commit each; tests pass and a screenshot is looked at each time):
1. Theme (dark/light palette + style sheet, own icons drawn in code) and Preferences.
2. Main window as docks + workspaces; Output and Debugger docks; Device dock; layout saved.
3. Form designer split: canvas in Design, its palette, Scene tree and Inspector as docks.
4. Files dock (tree, context menu).
5. Problems dock (live checks).
6. Project Settings page.
7. Project Manager start screen.
Keep every existing command-line option and test working (`--screenshot`, `--show`, `--tap`).

Done so far:
- Step 1 (2026-12-11): `src/theme.{h,cpp}`: Fusion + our dark/light palettes + a small
  style sheet, `Theme::icon()` drawn in code, `Theme::errorColor/warningColor`; File ▸
  Preferences... (theme, saved as `ui/theme`); `--theme dark|light|system` for
  screenshots; editors re-highlight on a theme change.
- Step 2 (2026-12-11): the window is docks around a `QStackedWidget` (`center_`):
  one document tab bar (`tabs_`), Design shows only form tabs and Script only code tabs
  (`setTabVisible`; `showTab()` switches), Device moves `deviceBox_` from its dock into
  the middle, Guide is its own page. Docks `files`, `output`, `debugger`, `device`
  (`docks_`); each workspace's `saveState` in `layout/<name>` (version `kLayoutVersion`),
  defaults in `applyDefaultLayout()`; View menu (workspaces Ctrl+1-4, docks, Reset
  Layout); the top bar has the workspaces centred and Run/Stop/debugging on the right;
  `--workspace NAME`. Qt 6's quit() closes the window, so a screenshot run saves its
  layout: use a fresh `XDG_CONFIG_HOME` for each screenshot.
- Step 3 (2026-12-11): `FormDesigner::setDocked(true)` (the window always docks;
  undocked stays for the tests): its palette (with a Find field), fields panel
  (Inspector) and a new Scene tree (`fillScene()`: controls under their pane, tab row's
  "Tab N" or split's side; dimmed when not shown; selection both ways) go in the docks
  `controls`, `scene`, `inspector` through `formStacks_`; the designer deletes them. The
  Design layout: Scene + Controls tabbed over Files on the left, Inspector right, Output
  below. `kLayoutVersion` 2. Test `test_designer::docked`.
- Step 4 (2026-12-11): the Files dock's icons (`FileIcons`, the theme's by kind; forms
  get the form icon) and its menu (`filesMenu`): Open, Open as Text (forms), New File /
  Folder / Form, Rename (F2), Delete (Del, to the trash, warns for main.lua and
  manifest.json), Copy Path, Show in Folder; open tabs of a renamed or deleted file are
  closed first (asking to save), a renamed open file opens again.
- Step 5 (2026-12-11): the Problems dock (`problems`, tabbed with Output; title with the
  count): `refreshProblems()` 600 ms after typing, a form change or a file change: Lua
  syntax of the editors' text (else the file), `checkPackage` for Lua apps (native: the
  last Check Package's, `packageIssues_`; its copy of a syntax error is left out), open
  forms' `problems()`, the last run's and build's errors (`runIssues_`, cleared by Run).
  A click opens the place (manifest.json: App Details; forms: the designer). Project ▸
  Check Package raises it. `--raise DOCK` for screenshots. `kLayoutVersion` 3.
- Step 6 (2026-12-11): Project Settings (`src/projectsettings.*`), a tab in the Script
  workspace (`showSettings()`): sections App (the `ManifestDialog` embedded as a widget,
  its buttons hidden), Icon (the `IconEditor` embedded) and Languages (lang/*.txt, Add
  String Files). Changes found by comparing `toJson()`/`toPbm()` with what was read
  (polled), `*` on the tab, Save / Save All / Revert. Project ▸ Project Settings, App
  Details and App Icon, icon.pbm in Files and manifest.json in Problems open it on their
  section; `--show icon|details` screenshots the page. Test `test_settings`.
- Step 7 (2026-12-11): the Project Manager (`src/projectmanager.*`), a page of `center_`
  shown at start (unless Preferences' `ui/openLast`) and by File ▸ Project Manager
  (`showManager()`: closes the project, hides the docks and the top bar; opening a
  project brings back the Script workspace's layout). Your Projects (`recentProjects`,
  30 at most, times in `recentTimes/<hex path>`; missing ones dimmed; Edit, Show in
  Folder, Remove from List) and Examples (Copy and Edit); tiles show the app's icon or
  first letter. `test_settings::recentProjects` (QSettings in test mode).

**All seven steps are done (2026-12-11).** Then (user, 2026-12-11): Rust examples and
the Project Manager's language filter (All / Lua / C / Rust, `manager/lang`; headings
per language under All; the last tab kept, `manager/tab`); `test_examples`.

**Round 2 (user, 2026-12-11), in this order, one commit each:** (1) Terminal + Device
Shell docks tabbed with Output, Problems and Debugger (`kLayoutVersion` 4; each starts
when first shown; `test_terminal`) — done; (2) — done, see Progress — forms for C, Lua and Rust: `forms/<name>.form`
(JSON, Studio's design file, never installed) generating Lua `forms/<name>.lua`, C
`src/forms/<name>.c/.h`, Rust `src/forms/<name>.rs`, with a generated dispatcher calling
handlers the user writes (double-click a control: go to / add its handler; the
Inspector's Events); old Lua-only forms still open; (3) — done, see Progress — code help over LSP (clangd,
rust-analyzer); (4) — done, see Progress — test recorder and Tests panel; (5) — done, see Progress — example previews; (6) — done, see Progress — Find in
Files and a command palette; (7) — done, see Progress — build-tools page; (8) — done, see Progress — Copy Again, form zoom, Device
screenshot. All 8 done. An idea not yet asked for: editor tabs per workspace that
remember their order.

## Next: round 3 and plugins (user, 2026-12-11) — planned

Progress: **the MCP tool server, part 1, done 2026-12-11**: `mcpserver.{h,cpp}` (the
protocol, no window), `mcplink.{h,cpp}` (a per-user `QLocalServer` with a token in the
settings folder, and the `--mcp` bridge that answers by itself while Studio is away and
replays `initialize` when it comes), `mcptools.{h,cpp}` (`StudioTools`, a friend of
`MainWindow`: project, Problems, guide and device tools), Preferences ▸ AI, the status
bar's "AI:" label; `tests/test_mcp.cpp`. **Part 2 done 2026-12-11**, so the
tool server is complete: `mcpedit.cpp` (the rest of `StudioTools`: `edit_file`,
`write_file`, `changes`, `form_controls/read/edit`, `tests`, `run_tests`),
`changereview.{h,cpp}` (the AI Changes page), `textdiff.{h,cpp}`. Every change is a file's
whole new text going through `propose()` → `decide()` → `putText()`, which refuses if the
file changed meanwhile and is one Undo step where the file is open; the user's unsaved
text stays unsaved. A tool call waiting for the user answers "still waits" after 45 s and
`changes` waits on. Refused: outside the project, hidden files, `build/`, `target/`, code
generated from forms, replacing a test's pictures. Asking is off per project in
`ai/changeWithoutAsking` (settings). `os/sdk/docs/src/ai.md` is the guide page. **The
every-screen check done 2026-12-11:** `screencheck.{h,cpp}` (`screenKinds()`,
`screenIssues()`, the preview package, and `ScreenDrawer`, which runs
`almanac-studio --draw-screen` once per screen, one after another: the OS has global
state, and this laptop little memory), `screensdialog.{h,cpp}` (Device ▸ On Every
Screen..., `--show screens` saves OUT-screens.png), the AI tool `every_screen`,
`tests/test_screens.cpp`. A panel added to the simulator goes in `screenKinds()`. The
edge checks run only for apps whose manifest says `"screen": "any"`. **Format and
rename done 2026-12-11:** `luacode.{h,cpp}` (our own Lua tokens, formatter and
scope reader: `formatLua` never splits or joins lines, checks that the tokens are the same
afterwards, and leaves every SDK example as it is; `luaPlaces`, `luaRenameProblem`),
`codeformat.{h,cpp}` (clang-format, rustfmt), `renamedialog.{h,cpp}`,
`LspClient::rename` (asks again on ContentModified), `CodeEditor::replaceText` (one Undo
step, breakpoints kept), `MainWindow::renameLua`/`renameNative` (clangd is shown the app's
unopened sources first). A rename opens the files it changes and saves nothing. Names that
a form owns, the device's and the SDK's are refused. Lua fields are matched by the
variable they are on; the others are offered unticked. `tests/test_{luacode,rename}.cpp`;
`STUDIO_LUA_DIR` and `STUDIO_FORMAT_DIR` try the formatter on other apps. **The Git panel done 2026-12-11:** `gitrepo.{h,cpp}` (runs the user's `git`, one command
after another; only the project's files when the repository is bigger; `commit --only`;
no force pushes, no rewriting; looking never takes Git's locks), `gitpanel.{h,cpp}` (the
dock and the Git Changes tab), `diffview.{h,cpp}` (shared with AI Changes),
`CodeEditor::setCommittedText` (the marks), `MainWindow::reloadFromDisk` (after a pull).
Discarded files go to the trash first. Branches are shown, not switched: that is the
Terminal's. `tests/test_git.cpp` uses a home folder of its own. **The Performance
tab done 2026-12-11:** `perfpanel.{h,cpp}` on `SimDevice::worked` (simlib's
`simlib_host_t.work`: each stretch of work in the device's time, what caused it, the
memory after it). Only the project's app from its last Run counts (not form previews).
Native apps show the app heap, Lua apps the Lua arena (and the heap once used). The OS's
Lua line hook is now on only while the debugger needs it: it made every Lua app up to 40
times slower on PCs with a slow clock. `tests/test_perf.cpp`. **Debugging C and Rust
apps done 2026-12-11** (gdb, Linux): native apps run in a process of their own,
`almanac-device` (`devicehost.cpp`: simlib on its main thread, a local socket to Studio,
`devicelink.h`), because gdb can't stop the process it belongs to; a crash or an endless
loop is no longer Studio's. `SimDevice::setNativeApp` chooses it, the rest of Studio sees
no difference. `gdbsession.{h,cpp}` speaks gdb's MI: only the project's files count as the
app's, stepping goes back out of libraries by itself, Pause while the app waits puts a
temporary breakpoint on each of its functions, and Rust's own printers show strings and
lists. gdb never gets the network (debuginfod off) or the user's .gdbinit. Without gdb the
app runs the same way and a crash is only reported. `tests/test_gdb.cpp`
(`STUDIO_TEST_RUST_GDB=` a built Rust project for its Rust part). macOS and Windows: no
debugger for native apps yet (lldb would be the macOS way). **Plugins, phase 1 (the loader) done 2026-12-11**
(`docs/plugins.md` "What works now"). Bindings never raise a Lua error while a C++ object
is alive (Lua jumps over destructors). **Phase 2 done 2026-12-11** (panels,
Problems, templates, control groups, hooks, project, editor and device calls, questions,
web, helpers): plugins reach Studio only through `PluginWorld`; their device commands are
an allow-list in `PluginWindow::command` (some simulator commands open files on this
computer: never add one of those). moc can't read long raw strings in a test: plugin code
lives in `tests/plugins/`. **Phase 3 done 2026-12-11**: a plugin is a
project (`Project::plugin`, no `.pda`), Run is `Plugins::tryOut` (agreed to once a folder,
loaded again on any change), tests by `--run-plugin-tests` (`plugintest.cpp`), template and
examples in `plugins/`, the guide's chapter in the OS repo. A new `studio.*` call joins
`pluginApiNames()`, that chapter and `checkPlugin`. **Phase 4 done 2026-12-11**: sharing
through Almanac stores (`docs/plugins.md` "Sharing"): `pluginstore`, `pluginbrowse`,
`pluginpackage`, `zipfile` (also writes the `.pda` files). What a store sends is checked
against its signed list before anything is unpacked; the package rules are also in
`../Almanac-Store/core/src/plugin.rs`. Selling waits for the real store. **The AI
panel done 2026-12-12** (`docs/ai.md` "How the panel is built"): `aichat`, `aipanel`, `pluginai.cpp`,
`secretstore`, `aiignore`, the examples `ai-local` and `ai-service`, `tests/test_ai.cpp`. A new AI tool must
go through `keptFromAi` for any path, and what an AI writes must never load anything. Not tried
with a real AI yet.

Plan in `docs/plugins.md`. Plugins in sandboxed Lua plus helper programs (JSON over
stdin/stdout, with permission); first kinds: commands and panels, linters, templates and
form controls, build and run hooks; shared through the Almanac Store; selling planned,
built later. Before plugins, in this order: every-screen check, format and rename, a Git
panel, a memory and speed panel, a C and Rust debugger. Plugins are **folders**, never
packed files (user, 2026-12-11): dragged into the plugins folder to install.
AI help (user, 2026-12-11), plan in `docs/ai.md`: Studio as an MCP tool server (built
in, off by default, local only), then the five improvements, plugins, and an AI panel.
**Studio favours no AI** (user, 2026-12-11): no provider built in, never a provider's
name in Studio's code; every AI, Claude included, is a provider plugin or an MCP client.

## Progress (Phase 14 in `os/CLAUDE.md`)

- [x] The simulator as a library (in the OS repo, 2026-11-26: `sim/simlib.h`).
- [x] First version (2026-11-26): projects from a template or an example, editor with
      highlighting and API completion, Run / Restart / Stop on the embedded device,
      syntax check before running, console with clickable errors, simulator commands,
      panel and color choice, erase the device.
- [x] Small things (user, 2026-12-11): `copyExample(..., fresh)` and `exampleCopied`
      (Open My Copy / Copy Again in `openExampleNamed`; `--example` never asks).
      `FormCanvas::setUserZoom` (0 is Fit) puts the canvas in a scroll area, with a zoom
      box and `designer/zoom` in the settings. `MainWindow::saveDeviceScreenshot` saves
      to `<project>/screenshots/`, which `Project::packageFiles` skips. `test_window`
      checks the whole window: open, run, screenshot, finding, palette, docks.
- [x] Build Tools page (user, 2026-12-11): `buildtools.{h,cpp}` (`buildTools(system)`
      lists the tools with install commands per system from `buildToolsSystem()`
      (os-release's ID/ID_LIKE); `readToolOutput`; `BuildToolsCheck` runs them all at
      once through `nativeBuildEnv()`), `buildtoolsdialog.{h,cpp}` (Help ▸ Build Tools...;
      `--show buildtools` saves OUT-buildtools.png). The device target is cargo-pda's
      `thumbv8m.main-none-eabihf`: keep it in step. `test_buildtools`. RISC-V (2026-12-13):
      Project ▸ Also Build for RISC-V Devices (`Project::setRiscv`, Studio's setting
      `riscvProjects`) adds `app.riscv32.bin`; left out of packages when it is off.
- [x] Finding (user, 2026-12-11): `search.{h,cpp}` (patterns, matches with line/column,
      `searchableFiles`, `replaceAll` with `\N` groups, `fuzzyScore`), `findwidgets.{h,cpp}`
      (`FindBar` under the editor tabs in `editorPage_`, with highlights from
      `CodeEditor::setSearchHighlight`; `SearchPanel`, the "search" dock, which reads open
      files through `editorFor` and writes them in one undo step; `CommandPalette`, filled
      from the menu bar's actions and the project's files by `showPalette`). There is a new
      Edit menu, and `kLayoutVersion` is 6. Screenshot options `--find TEXT` and
      `--palette TEXT` (a visible palette is saved as OUT-palette.png). `test_search`.
- [x] Example previews (user, 2026-12-11): `examplePictures` / `scriptPictures` in
      `examples.cpp` read the screenshot scripts that install an example (a `copydir`
      whose source ends with `sdk/examples/<x>.pda`, `../<x>.pda` or `@PKG@`), and collect
      the `check` pictures taken after `app <id>`, until another app or `key home`.
      `$THEME` becomes mono or color. The Project Manager shows them beside the list
      (`updatePreview`, cached per folder and colour). `test_examples` `previews`.
- [x] Test recorder and Tests panel (user, 2026-12-11): `apptests.{h,cpp}` (`TestRecorder`:
      `SimDevice::penSent/keySent` to script lines; `TestRunner`: one `almanac-studio
      --run-test SCRIPT --project DIR --work DIR [--update-refs]` process per test, through
      the OS's `simlib_run_script`, failures parsed from "script:line: why" and "actual
      image written to"), `testspanel.{h,cpp}` (the Tests dock, `CompareDialog`). Tests are
      `<project>/tests/<name>.txt` with pictures in `tests/ref/`. `Project::packageFiles`
      skips `tests/`. A script's `# panel: NAME` line picks the panel, and `mode color`
      sets colour. A recording starts the app on an erased device (native apps after
      their build), and its pictures come from playing it back. `SimDevice` drops a stale
      `runningChanged(false)` from a run that was restarted. `test_apptests`.
- [x] Battery cost (2026-12-18, plan item 9): `battery.{h,cpp}` (`BatteryEstimate`: the work's
      device times, wakes, and simlib_work_t's new `keeps_awake`, `wifi`, `bluetooth`, `background`,
      `light`, `net_requests`, with os/battuse.h's typical currents) on the Performance dock's
      battery line, its advice in the line and tooltip; `test_perf` batteryEstimate/batteryWindow.
- [x] Pretend web responses (2026-12-18, plan item 9): `pretendweb.{h,cpp}` (Device ▸ Pretend Web...;
      the project's `tests/pretend.txt` of `web pretend URL FILE [STATUS] [TYPE]` lines, answers in
      `tests/pretend/`, `# pretend: off`), sent as `simlib_options_t.commands` before the app starts
      (`SimDevice::setStartCommands`, and over the DeviceLink's Start for C and Rust apps);
      `test_pretend`. The OS side: `web pretend`, `web pretend-clear` (os/sim/web_fake.c).
- [x] Screen-test comparison (2026-12-18, plan item 9): `CompareDialog` (testspanel.cpp) goes through every
      failed picture (`ComparePair`, Previous/Next), boxes the changed area (`changedArea`), and views Side by
      Side, Slide Between, Blink and The Change, Enlarged (`ComparePicture`, the choice kept in
      `tests/compareView`); Use the New Picture (then the next) and Use All New Pictures, applied by
      `TestsPanel::compare` from `kept()`; `test_apptests` compareViews.
- [x] Store page preview (2026-12-18, plan item 9): `storepreview.{h,cpp}` (Project ▸ Preview Store Page; the
      entry and page as Almanac-Store's core/src/lib.rs writes them, signed by the OS's `simlib_sign` with a
      fixed throwaway seed, `web serve-dir www.test /studio-preview`, the source and the Store's cache written into
      the device's flash/sd while it is off, then Store started); `test_pretend` storePreview. A change to the
      store's catalog or page format goes into `StorePreview::make` too.
- [x] Reload keeping state (2026-12-18, plan item 9): `runjournal.{h,cpp}` (`RunJournal`: each Run copies the device's
      `flash/` and `sd/PDA/appdata/<id>/` and records `penSent`/`keySent` from the first frame; Run ▸ Reload Keeping
      State (Ctrl+Shift+F5) puts the copy back in `startOnDevice` and replays the input, pauses at most 400 ms);
      `test_window` reloadKeepingState.
- [x] A card panel (2026-12-18, plan item 9): `cardpanel.{h,cpp}`, the Card dock tabbed with Files and Git
      (`kLayoutVersion` 11): a `QFileSystemModel` on the device's `sd/PDA`, App's Folder, Add/drop, New Folder,
      Delete (never above `PDA/`), `CardFileDialog` for text (UTF-8 under 1 MB) and pictures; `resetRoot()` after
      every `device_->erase()`. `test_window` cardPanel.
- [x] Command errors in Output (2026-12-18, plan item 9): the OS's `script_command` logs a failure as an error with
      the tag `command` (OS ec78e34); `onLog` adds a status message and, for an unknown command, a note. `test_window`
      commandErrors.
- [x] A project map (2026-12-18, plan item 9): `projectmap.{h,cpp}`, the Map dock tabbed with Files (`kLayoutVersion`
      12): `ProjectMap::build` (Screens, Code, Device Calls with `permissionFor`, Files on the Card; Lua by
      `luaTokens`, C and Rust by lines), read again with the Problems timer. A new permission key in the manifest gets
      a line in `permissionFor`. `test_project` projectMap/projectMapC, `test_window` mapDock.
- [x] Studio translated (2026-12-18, plan item 9): the OS's nine languages, Preferences ▸ Language (the
      computer's own by default, from the next start; `--language TAG` once), `studiolang.{h,cpp}`. **Words go in
      `i18n/strings.tsv`** (English as the code writes it, then es fr de ja it pt_BR pl uk el; `\n` for a line break,
      the same `%1`s and one `&` each), then **`tools/translate.py`** (lupdate in a temporary folder, lrelease into
      `i18n/studio_<tag>.qm`, kept in the repository and built in by `i18n/i18n.qrc`; `--check` checks the table).
      Every short text (32 characters or fewer: menus, buttons, labels, short messages; 1,142 rows, 1,238 of the
      1,915 places) is translated; longer ones (tool tips, explanations) show in English until rows are added for
      them. A new short text gets its row with the code. First versions nobody has checked.
      `test_window` languages.
- [x] Going back to an earlier moment (user, 2026-12-13): `history.{h,cpp}` (`MomentBar` under the
      device, `HistoryPanel` in the History dock), fed by `SimDevice::momentPassed` from
      `simlib_host_t.moment` (what was called, the variables as text). At most 500; the same call
      with nothing new is counted, not kept. Lua only; looking, not turning the app back.
      `test_history`. A new dock needs `kLayoutVersion` raised.
- [x] First App Lesson (user, 2026-12-13): `lesson.{h,cpp}`, a dock shown only while the lesson's
      project is open; text and checks in `lessons/first-app/steps.md`, main.lua after each step
      in `N.lua` (the test holds every quoted line to it, and plays the whole lesson in the
      window). Started from the Project Manager's Your First App and Help. `test_lesson`.
- [x] Speed figures in tests and Fill the Card (user, 2026-12-13): `testspeed.{h,cpp}`, the
      file `tests/ref/<name>.speed` (its format in the header; steps matched by their text;
      instructions compared only on the same kind of computer, else the device's estimated ms,
      less strictly). Slower is a warning, never a failure. The costs come from
      `simlib_host_t.work` with the script's `line`. `fillcard.{h,cpp}`: always the same
      made-up records; the device must be off. `test_apptests`.
- [x] Code help over LSP (user, 2026-12-11): `lsp.{h,cpp}` (`LspClient`: JSON-RPC over
      stdio, whole-text sync, completion / definition / hover / publishDiagnostics; lines
      from 1, columns UTF-16 from 0), one per C or Rust project (`MainWindow::startCodeHelp`;
      clangd with `--compile-commands-dir=build/sim`, no background index, fallback flags
      for the SDK before the first build, restarted once the build made the commands;
      rust-analyzer with defaults). Builds export compile commands
      (`CMAKE_EXPORT_COMPILE_COMMANDS` in `nativeBuildEnv()`). Editors: `CodeHelp` hooks,
      `setDiagnostics` (wavy lines, tooltips), definitions outside the project open
      read-only (`openLocation`); the diagnostics also go to Problems. `test_lsp` (clangd
      always when installed; rust-analyzer with `STUDIO_TEST_RUST_ANALYZER=1`).
- [x] Forms for C, Lua and Rust (user, 2026-12-11; `os/docs/decisions.md` 2026-12-11):
      `forms/<name>.form` (JSON, `Form::toJson/fromJson`, never installed:
      `Project::packageFiles` skips it) is the source; saving writes the project
      language's code (`formcode.{h,cpp}`: `saveForm`, `formToC`, `formToRust`; Lua is
      `Form::toLua`). The C and Rust writers follow `os/firmware/lua/lua_pda.c` call for
      call (keep them in step with it); the style and icon constants come from lua_pda.c's
      `k_styles` and pda.h at configure time (`gen/form_tables.h`). Each control kind's
      event (`eventFor`) and handler name (`FormControl::handler`, default
      `<name>_<verb>`); dispatchers in all three; `addHandler` puts a handler in
      `main.lua` / `src/main.c` / `src/lib.rs` (the Inspector's Events, double-click,
      `MainWindow::goToHandler`). Rust: only making a control stops `create()` (`?`), as
      in the binding; C apps redraw after a set themselves (`pda_ctl_draw`), Lua's
      `pda.set` does it. `test_formcode` runs one form as Lua, C and Rust apps and compares
      the screens. Options `--select NAME`, `--handler NAME` (screenshots).
- [x] Form designer (2026-11-26): forms are generated Lua, `forms/<name>.lua` (user's
      choice; `os/docs/decisions.md` 2026-11-26). Read back by running the file with the
      device's Lua against a recording `pda`, twice at two screen sizes (anchors). Live
      preview: the `studio-form` package on Studio's simulated device. Image control
      (2026-11-26): the icon editor in image mode, bits written as hex through a local
      `hex()` in the form. Several controls at once (2026-11-26): Shift+click, rubber band, Ctrl+A;
      move, nudge, copy, delete together; align, same size, spread (`Form::align`).
      Styles (2026-12-08, pda.h revision 8): a Style field on labels, buttons, check
      boxes, push buttons, fields, lists, repeat buttons, sliders and progress bars (the
      device's names, combinations offered ready-made), Password / Numbers only on
      fields, a group on check boxes (radios), an icon on buttons; a switch's default
      size, a chomp bar's height and an icon button's missing icon are checked.
      Revision 9 (2026-12-08): Chart (values always written, min/max, line/bar/spark/
      dots), Month calendar (year 0 = today's month; a month or day without a year is
      reported), Keypad (digits/phone/hex) and Icon (the 24 names) in the palette; label
      shapes badge/divider/dotted/group/digits, search fields, detail lists.
      Revision 10 (2026-12-08): Ink pad (classic/sign), Toolbar and Colour swatches in
      the palette; button hold, field combo (its choices), list grid/outline, slider
      stars, progress gauge/dots; a small gauge and a combo without choices are
      reported. Items, like a chart's values, are always written (the device starts
      with none).
      Revision 11 (2026-12-08): Scroll pane. A control placed in a pane's view goes in
      the pane (`FormControl::pane`, its `r` then in the pane's content, no anchors;
      In pane: in the fields panel moves it in or out where it shows); the mouse wheel
      scrolls a pane in the designer (view state, `pda.set` lines in the preview only,
      never in the saved file); removing a pane removes its controls, as on the device.
      Revision 12: up to 256 controls (`Form::kMaxControls`). Revision 13 (2026-12-08):
      styles label middle, list icons, popup button, field suggest/view, stepper
      inline/wheel/pages, slider hearts/dots, progress meter/busy, tabs segment/bottom,
      scroll bar arrows; a suggest field without choices and a wheel under three lines
      tall are reported.
      Revisions 22-24 (2026-12-09): text views (`PropType::LongText`, a multi-line
      editor, written as one Lua string), QR codes (levels as styles) and pictures
      (`file`, a name or `pkg:path`; the preview copies `pkg:` pictures from the project
      into its own package so they show as the app will).
      Revision 25 (2026-12-09): table column titles (`heads`, written only when there
      are some), `sort` and `desc`; list styles multi and tree; tab style path; a field's
      `hint`.
      Revision 26 (2026-12-09): duration selectors (`secs`, style seconds), countdowns
      (`secs`, `run`, font, align, styles up and digits) and the month's week style.
      Revision 27 (2026-12-09): two sides (`split`, fill-anchored when made; style one or
      both). Controls on a side keep `split`/`side` and a place from the side's corner,
      drawn cut to the side as the device does; the designer shows one side at a time
      (Shown here, or a click on Back) unless the panel is 320 wide or more.
      Revision 28 (2026-12-09): keyboard focus. No new control: the Tab order is the
      order the controls are written (`Form::writeOrder`, `tabOrder`, `keyFocusable`,
      matching the device's `ui_form_focusable`); the canvas's menu has Show Tab Order
      (numbers) and Earlier/Later in Tab Order (one undo step).
      Revision 29 (2026-12-09): the network. No control: App Details' Network box writes
      the manifest's `"net": true`, Check Package warns when Lua calls `pda.fetch` or
      `pda.connect` without it; completion comes from `lua_pda.c` as always.
      Revision 31 (2026-12-09): the built-in apps' records. App Details' Records box
      writes `"records": true`; Check Package warns when Lua calls `pda.records`,
      `pda.record`, `pda.put_record` or `pda.delete_record` without it.
      Revision 32 (2026-12-09): reading the card's documents. App Details' Tracks box
      writes `"tracks": true`; Check Package warns when Lua reads the `"track"` kind
      (`pda.documents`, `pda.document_size`, `pda.read_document`) without it.
      Revision 33 (2026-12-10): languages. App Details' Languages line (tags, the
      default first) and Names table (the launcher's name in each other language) write
      `"languages"` and `"names"`, checked with the device's `lang_tag_ok()`; Check
      Package reads the string files `lang/<tag>.txt` with its `lang_find()` (keys the
      code passes to `pda.tr` / `pda::tr` / `pda_tr` missing from the default file, texts
      missing from the others, files no listed language reads, lines it skips, over
      32 KB, not UTF-8); Project ▸ Add String Files writes the missing ones (`langfiles`);
      Device ▸ Languages... opens the device's own Language screen.
      Revision 34 (2026-12-10): word suggestions. The designer's fields have a "Word
      suggestions" box (on by default; off writes `words = false`); `pda.words` comes
      to the editor's completion from the OS's bindings.
      Revision 37 (2026-12-12): the device's parts (`pda.feature`). App Details' Device
      parts table edits the manifest's `"uses"`; Check Package warns about `pda.location`
      without it; Device ▸ Module plugs a simulated module in; Device ▸ Parts... chooses
      what the simulated device has built in or lacks (`SimDevice::setParts`,
      `simlib_options_t.builtin/without`, from the next run).
- [x] Icon editor (1-bit `icon.pbm`, read as the device reads it), App Details (manifest,
      with the device's limits and `pkg_category_ok()`), Check Package (the device's
      package rules; Run stops on errors), Install to Card (a mounted card, as a USB copy
      would; Almanac Desktop's Apps on Card does the same with the device's `pkg.c`).
      2026-11-26.
- [x] Debugger (2026-11-26): breakpoints in the gutter, step in/over/out, pause, call
      stack and variables; the OS side is `os/sim/debug.c` through the Lua runtime's line
      hook (simlib.h "Debugging Lua apps").
- [x] The guide built in (2026-11-26): `guide.cpp` reads `os/sdk/docs` (SUMMARY.md,
      `{{#include}}`, figures; screenshots cropped from `tests/ui/ref` per `images.txt`,
      as `tools/docimages.py` does), `guideview.cpp` shows it; F1 = help on a call.
      Keep `guide.cpp` in step if the docs' conventions (`sdk/docs/README.md`) change.
- [x] C and Rust projects (2026-11-26, Phase 10): `Project::Lang` (CMakeLists.txt / Cargo.toml
      decide), templates (`os/sdk/templates/c`, the Rust SDK's `cargo pda new`),
      `nativebuild.cpp` runs `os/tools/pdabuild.sh` before Run and Install (device build),
      compiler errors located (`findBuildLocation`), `Project::packageFiles()` installs
      only what the device needs, C/Rust highlighting; `tests/test_native.cpp`.
- [x] Used as a newcomer (user, 2026-12-12), and what that showed put right: `luaHint`
      (luacheck: Lua's messages in plain words, names of `pda.*` calls guessed from a
      misspelled one); the designer's **Use This Form in main.lua** (`connectForm`: Lua
      only, undone in one step, left alone when main.lua is laid out in another way);
      New Project says where the project goes or what is wrong, with Browse; the start page
      lists Tally and Hello first and opens the guide without a project (`managerBack_`);
      check boxes can be seen on the dark theme (`BoxStyle` in theme.cpp); only the page
      that shows limits how small the window may be. `test_window` `newcomer`,
      `test_luacode` `hints`, `test_formcode` `connects`. Ideas that need the user's word:
      `docs/suggestions.md`.
- [x] Starters (user, 2026-12-12): New Project starts from an empty app, a list kept on the
      card, a form with handlers, or a drawing with a timer, in Lua, C and Rust: `starters/`
      (its layout is in `src/starters.h`), put over the language's new project, the form's code
      made then. `tests/test_starters.cpp` builds and runs all twelve and compares the three
      languages' screens; after changing one, run it with `ALMANAC_UPDATE_PICTURES=1` and look
      at `starters/*/picture.png`. Found by them: a C form's text fields couldn't be read by
      the app (now `main_name_text`, in the form's header).
- [x] The device's newer parts in the Device menu (2026-12-16, os d3ebb30): **Sound** (plug in or
      unplug headphones, Bluetooth headphones nearby or away, their buttons), **Fitness Band** (the
      pretend BLE band of revision 50: heart rate, battery, range), **Show Glance Cards** (revision
      51, off on a new device) and Parts' **Speaker and Headphone Jack** (`speaker`). `test_device`
      `soundOutputs`, `test_window` (the palette finds them). A new simulated part or fake device in
      the OS gets its line here too.
- [x] Testing what happens with nobody there, and the app's own log (user, 2026-12-16, os 356e7ac):
      **Device ▸ Press the Power Button**, **Skip Ahead** (15 min to a day, the simulator's `skip`
      in 5- or 15-minute steps so each background run happens once), **Hand to the Device** (Open
      a Link, Open a File, Send Text: the simulator's `open` and `share`); the **App Log** dock
      (`src/applogpanel.{h,cpp}`: `pda.log` lines live, the card's `PDA/logs/<id>.log` of earlier
      runs, a new `<id>.crash.txt` shown and its line marked); each project's open tabs, their order
      and each workspace's current one come back when it opens (`tabs/<folder>` in the settings).
      `test_device` `handsThingsOver`, `test_window` `appLog`, `tabsKept`.
- [x] New versions (user, 2026-12-12): `src/newversion.{h,cpp}` asks GitHub's latest release once
      a week, only after a yes on the start page or in Preferences (`updates/look`); it sends
      the name Almanac-Studio and nothing else. A release's tag is `v<version>`; the version is
      `project(... VERSION)` in CMakeLists.txt.
- [x] Windows and macOS: built, tested, packaged and started by every CI run.
- [x] 0.8.0 published 2026-12-19 (the user's word). For the next one: raise the version in CMakeLists.txt, write
      `packaging/release.md`'s "New in" list afresh, push, wait for a green build, then (the user decides)
      `git tag v<version>` and push it: CI makes a draft release; check its files, then publish it, which tells
      older versions' weekly look. Not signed for Windows or macOS (needs certificates, which wait until the device is sold: user, 2026-12-19).

## Making games (user, 2026-12-20; the OS's `docs/games.md`)

Every suggestion approved: a tilemap editor with a grid of any size for placing and snapping, a sprite editor with
animations and onion skin, scenes, game tools, starters, the guide's chapter. Maps and tilesets are **Tiled's JSON
files** (`.tmj`, `.tsj`, user's choice), which the device reads (`pda.h` revision 66, `os/firmware/os/game_*.c`).
- [x] The map editor (2026-12-20): `tiled.{h,cpp}` (the model; what Studio doesn't edit is kept in each part's
      `raw`), `gamedoc.h` (what the window needs from a game editor's tab: Design workspace, saving, reloading),
      `mapeditor.{h,cpp}` (Stamp with a block of tiles, Fill, Rectangle, Eraser, Pick, Objects: points, rectangles and
      tile objects snapped to a grid of any size and offset, Alt for free; layers, "over the sprites", the chosen
      tile's Solid/Platform/class saved to its `.tsj`, the device's screens marked, zoom, undo by snapshots), Project ▸
      New Map... and the Files menu's. `test_game`. Default names written into files (layers, `level1`) are never
      translated. Keep a test's references into `map()` short-lived: undo steps share Qt's lists.
- [x] The sprite editor (2026-12-20): `sheeteditor.{h,cpp}` opens any `.tsj` (sprite sheets and tilesets): frames
      drawn pixel by pixel in the panel's eight colours or clear (Pencil, Eraser, Fill, Pick, the right button
      picks), onion skin, each frame's collision box (`pda.frame_box`), class, Solid/Platform and properties, named
      animations (the name on the tile that keeps the frames, as the device finds them) with each frame's time and a
      preview, frame size, Add Row; Project ▸ New Sprite Sheet... `test_game` sheets.
- [x] The game tools (2026-12-20): Device ▸ Game (Speed, Pause, Go On, One Frame, Collision Boxes), the simulator's
      `game ...` commands; `test_window` gameTools.
- [x] The game starters (2026-12-20): `platformer`, `adventure`, `puzzle` in Lua and Rust only (`Starter::langs`; New
      Project says so for C), their art and Tiled maps in `starters/<id>/common/` drawn by `tools/mkstarterart.py`
      (Pillow; run it after changing the art, then `ALMANAC_UPDATE_PICTURES=1 test_starters`), the Lua ones with the
      SDK's `scene.lua` (`Starter::sdkFiles`), the Rust ones with an enum of scenes. `test_starters` compares the
      titles (and the puzzle's moves) in both languages; the real-time two must start and move.
- [x] Held keys in recorded tests (2026-12-20): `TestRecorder::key` writes a press let go within 300 ms as `key NAME`,
      a longer one as `key NAME down`, a wait, `key NAME up` (games read held buttons); `test_apptests` heldKeys.
- [x] Scenes in Studio (2026-12-20): Project ▸ New Scene... (a Lua `scenes/<name>.lua` from a template, the SDK's
      `scene.lua` copied in when missing) and Run ▸ Run from Scene (`startScene_`: `scene_start.lua` is written into
      the installed copy only, read by the OS's `scene.lua`); `test_window` runFromScene.
- [x] A game's frame rate (2026-12-20): `simlib_work_t.fps_asked`/`fps` through `DeviceWork` (and the device
      process's link) into the Performance dock's "Frames" line, shown while frames run; `test_perf` frames.
- [x] Animated tiles and files from Tiled itself (overnight list 2026-12-21): the map editor plays Tiled's tile
      animations as the device does (`shownTile`, "Play animations"), a chosen tile's Frames ("tile:ms ...", "+ Next")
      saved to its tileset, a corner mark on animated tiles in the palette, image layers drawn (offset, repeat);
      group layers read and written (`Layer::depth`: a group's layers follow it, one deeper; `Map::shown`,
      `blockEnd`; a layer moves only within its group); gzip layers (read with the OS's `os/gzip.c`, written as
      qCompress's deflate in a gzip member); a tile's class kept as Tiled writes it (`"type"`), plain base64's
      `"compression": ""` and a tile's collision shapes kept. `test_game` tiledFiles reads and writes back the OS's
      `tests/ui/game/tiledcheck.pda` (made by Tiled 1.12.2 through `mktiled.py`) unchanged; animatedTiles.
- [x] The tune editor and the sound-effect maker (overnight list 2026-12-21): `mml.{h,cpp}` (studio_core: a voice read
      exactly as `os/firmware/os/game_tune.c` reads it, so keep the two the same; `.mml` files with `@0`-`@2` voices and
      `;` notes; the speaker's square waves; WAV; the code for the app, `sounds/<name>.lua|h|rs`, marked "made by
      Almanac Studio from", never written over a file without the mark; the effect maker's presets and seeded
      randomness), `tuneeditor.{h,cpp}` (piano roll, a click on a note selects and plays it, note buttons with a
      length, mistakes underlined with their line, Export WAV, Sound Effect... into a voice). Sound only when Qt
      Multimedia is found (`STUDIO_AUDIO`; CI builds without it: Play is off, WAV export stays). Project ▸ New Tune... /
      New Sound Effect... `test_tune`, `test_window` tunes.
