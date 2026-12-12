# Plugins for Almanac Studio (plan)

Status: **phase 1 (the loader) done 2026-12-11**, the rest is a plan. This page holds the choices
made and the steps to build them. Change it as decisions are made.

## What plugins are for

App makers write plugins that help other app makers: a linter for a coding style, a
converter for a kind of picture or data, a template for a kind of app, a panel that
edits a game's levels, a step that makes an app's help pages before Run. Plugins can be
shared through the Almanac Store, and later sold there.

## Choices made (user, 2026-12-11)

- **Language: Lua, plus helper programs.** A plugin is Lua 5.4 running in Studio, in a
  sandbox. A plugin may also start **helper programs** in any language, with the user's
  permission. A helper talks JSON messages over stdin/stdout, the way the code-help
  servers do (`lsp.cpp`).
- **The first version's kinds:** commands and panels; linters (Problems); templates and
  form controls; build and run hooks.
- **Selling: planned now, built later.** The formats leave room for prices and licences.
  Sharing free plugins comes first. Selling waits until the real store's hosting and
  terms are settled (`os/docs/store.md`, `os/docs/licensing.md`).

## A plugin is a folder

**Always a folder, never a single packed file** (user, 2026-12-11): it is easier, and a
user installs a plugin by dragging its folder into Studio's plugins folder (Manage
Plugins has Open Plugins Folder, and dropping a folder on the window installs it too).
Studio notices new and removed folders while it runs.

```
wordcount/
  plugin.json                the manifest
  main.lua                   loaded when the plugin turns on
  icon.png                   24 x 24, optional
  helpers/                   optional helper programs or scripts
    linux-x86_64/count
    windows-x86_64/count.exe
    macos-arm64/count
    count.py                 or a script, run with an interpreter the user has
  templates/, controls/      optional files the plugin offers
  README.md                  shown on its page in the Plugins window and the store
```

`plugin.json`:

```json
{
  "id": "wordcount",
  "name": "Word Count",
  "version": "1.0.0",
  "author": "...",
  "description": "Counts the words in an app's string files.",
  "studio_api": 1,
  "permissions": ["project.read", "problems"],
  "helpers": {"count": {"linux-x86_64": "helpers/linux-x86_64/count",
                        "script": "helpers/count.py", "interpreter": "python3"}},
  "licence": "MIT",
  "price": 0
}
```

- `studio_api` is the plugin API's major version. Studio refuses a plugin built for a
  newer major version and says why. Additions to the API never raise the major version
  (the same rule as `pda.h`).
- `price` stays 0 until selling is built.
- The folder's name doesn't matter; `id` does. Two folders with the same `id`: Studio
  uses the newer version and lists the other as a duplicate.

## Where plugins live

- Installed plugins: one folder each in Studio's plugins folder
  (`QStandardPaths::AppDataLocation` `/plugins/`). A plugin's settings and files go in
  `/plugin-data/<id>/`, outside its folder, so replacing the folder with a new version
  keeps them.
- A project can list the plugins it needs (`studio.json`'s `"plugins"`). Opening it
  offers to install the missing ones. A plugin's code is never stored in the project.
- **Plugins ▸ Manage Plugins...**: installed plugins (turn on or off, settings,
  permissions, remove, Install from File...). A Browse tab comes with phase 4.

## Permissions

Asked for in the manifest and approved on install. New permissions in an update ask
again. Without a permission, the call fails with an error the plugin can show.

| Permission | Allows |
|---|---|
| (none) | commands, panels, its own `data/` folder, reading the project's name and language |
| `project.read` | reading the open project's files |
| `project.write` | changing and adding project files (one undo step each, shown in the Output) |
| `problems` | adding entries to the Problems tab |
| `device` | simulator commands, taps and keys, the device's screen picture |
| `build` | build and run hooks |
| `net` | HTTPS requests (the address shown in the permission dialog when it is fixed) |
| `helpers` | starting the plugin's helper programs |

The `helpers` permission is the big one: a helper is an ordinary program with the user's
rights, outside the sandbox. The dialog says so plainly. Store plugins that use helpers
get a mark on their page.

## The Lua sandbox

- Its own Lua state per plugin, never the device's. The standard libraries without
  `io`, `os.execute`, `os.remove`, `package.loadlib`, `debug` and `load` of binary
  chunks. `require` loads only the plugin's own `.lua` files.
- A memory limit (default 64 MB) through the state's allocator. A time limit: a call that
  runs longer than 2 s is stopped with an error (a count hook), so a stuck plugin can't
  freeze Studio. Long work goes into a helper, or into steps through `studio.later`.
- Errors go to the Output with the plugin's name, file and line. A plugin that fails
  three times in a row turns itself off and says so.
- The OS's own Lua build makes these states, with our allocator (checked 2026-12-11).
  `setmetatable` refuses `__gc`, whose functions would run without the time limit.

## What works now (phase 1)

`src/plugins.{h,cpp}` (package, sandbox, which are on), `src/pluginsdialog.{h,cpp}`,
`tests/test_plugins.cpp`. In a plugin's `main.lua`:

| Call | |
|---|---|
| `studio.command{id=, title=, run=, menu=, key=}` | a command in Plugins ▸ (its name), or in the menu `menu` names ("Project"); also in the command palette. A key Studio or another plugin has already isn't taken |
| `studio.log(...)`, `print(...)` | a line in the Output tab |
| `studio.notify(text)` | the same, and in the status bar |
| `studio.later(ms, fn)` | calls `fn` once, later |
| `studio.setting(name, default)`, `studio.set_setting(name, value)` | kept between runs: texts, numbers, true or false |
| `studio.api`, `studio.plugin.id/name/version` | |
| `require("lib.words")` | the plugin's own `lib/words.lua` |

The permissions are asked for and kept already; the calls they allow come with phase 2.

## API version 1 (`studio.*`)

A first sketch; the reference is written in phase 3.

- **Commands:** `studio.command{id, title, menu = "Tools", key = "Ctrl+Alt+W", run = fn}`.
  They appear in the plugin's menu under **Plugins**, or in a named menu, and in the
  command palette.
- **Panels:** `studio.panel{id, title, dock = "bottom"|"left"|"right"}` returns a panel
  that holds simple widgets (`label`, `button`, `field`, `list`, `tree`, `check`,
  `choice`, `picture`, `text`) in rows and columns, with callbacks. They are Studio's own
  widgets, so they follow the theme. No raw Qt.
- **Problems:** `studio.problems.set(source, {{file, line, col, level, message}, ...})`;
  `studio.on("saved", fn)` and `studio.on("opened", fn)` to check as the user works.
- **Templates and controls:** files under `templates/` show up in File ▸ New Project
  and New File. A control under `controls/` is a preset group of form controls (a JSON
  piece of a `.form`) that shows up in the designer's Controls dock.
- **Build and run hooks:** `studio.on("before_run", fn)`, `"after_build"`,
  `"before_install"`. A hook may change project files (with `project.write`) or stop the
  run with a message.
- **Project files:** `studio.project.files()`, `read(path)`, `write(path, text)`,
  `open(path, line)`; `studio.project.info()` (id, name, language, panel).
- **The editor:** the open file's text and selection, insert or replace text (one undo
  step).
- **The device:** `studio.device.command(text)` (simulator commands), `tap(x, y)`,
  `key(name)`, `screen()` (a picture to save or show).
- **Helpers:** `studio.helper("count")` starts one and returns an object with
  `call(method, params, callback)` and `on(notification, fn)`. JSON messages framed like
  LSP's (`Content-Length`). Studio stops helpers when the plugin turns off or Studio
  quits.
- **Other:** `studio.log`, `studio.notify`, `studio.ask` (a question with buttons),
  `studio.choose_file`, `studio.setting` / `set_setting` (the plugin's settings),
  `studio.http` (with `net`), `studio.later(ms, fn)`.

## Making a plugin

- File ▸ New Project ▸ **Plugin** makes a plugin folder from a template. **Run** loads
  it into this Studio for testing, and reloads it after each save. Errors are shown at
  their line, as for apps.
- Plugin tests: Lua test files run by `almanac-studio --run-plugin-tests DIR`, with a
  pretend project and device.
- A chapter in the guide (`sdk/docs`, "Plugins for Almanac Studio") and three example
  plugins: a string-file word counter (linter), a "Game" project template, and a
  helper-based asset converter.

## Sharing (phase 4)

- **Project ▸ Publish Plugin...** sends the folder to the Almanac Store, like apps
  (`almanac-server`, the same account and API tokens). The store's catalogs already
  reserve `"kind": "plugin"` with `"for": "studio"` (`os/docs/store.md`). The store
  packs the folder only to carry it; Studio unpacks it into the plugins folder, so the
  user only ever sees folders.
- Studio checks a plugin's SHA-256 against a signed catalog, as the device does for
  apps, and offers updates. Plugins installed from a file are marked "not from a store".

## Selling (later)

Planned so nothing has to change in the formats:
- `price` in the manifest and the catalog. Bought on the store's website.
- A **licence**: a small file signed by the store's key that names the plugin and the
  buyer's account. Studio checks it before turning a paid plugin on. It works offline.
- Honest limit: Lua code ships as readable text, so a licence discourages copying but
  can't stop it. Authors who need more can put the valuable part in a compiled helper.
- Payments, payouts, refunds, taxes and the store's terms belong to the store's own plan
  and wait for its hosting and legal setup.

## Phases

1. **The loader** (done 2026-12-11)**.** Packages, the Lua sandbox with limits, permissions, Manage Plugins,
   Install from Folder and drag and drop, commands in the Plugins menu and the palette, `studio.log`.
2. **The first kinds.** Panels, Problems, templates and form controls, build and run
   hooks, project and editor calls, the device, helpers.
3. **Making plugins.** The Plugin project, Run to test with reload, plugin tests, the
   guide chapter, three examples.
4. **Sharing.** Publish Plugin, the Browse tab, store checks, updates.
5. **Selling** (when the store is ready).

## Other improvements agreed the same day (user, 2026-12-11)

Proposed order: smallest first, and before plugins, so the plugin API can offer them:
1. **Every-screen check** (done 2026-12-11)**:** a form drawn on all three panels in mono and colour side by
   side, with overflowing or unanchored controls listed in Problems.
2. **Format and rename** (done 2026-12-11)**:** Format Document (clang-format, rustfmt, a Lua formatter) and
   rename a name everywhere, through the code-help servers where they can.
3. **A Git panel** (done 2026-12-11)**:** changed files marked in the Files dock, change marks beside the code,
   commit, push, pull and history.
4. **Memory and speed panel** (done 2026-12-11)**:** a live graph of the app heap and Lua memory, and how long
   each screen takes at the device's speed (needs a few `simlib` calls in the OS).
5. **Debugging C and Rust apps** (done 2026-12-11, with gdb, on Linux)**:** gdb or lldb on the simulator's build of the app
   (`app.so`), with Studio's breakpoints, stepping, call stack and variables.
