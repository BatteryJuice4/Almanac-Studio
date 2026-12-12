# Plugins for Almanac Studio (plan)

Status: **phases 1 to 4 done 2026-12-11**, selling is a plan. This page holds the choices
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
- Later: a project can list the plugins it needs (`studio.json`'s `"plugins"`). Opening it
  offers to install the missing ones. A plugin's code is never stored in the project.
- **Plugins ▸ Manage Plugins...**: installed plugins (turn on or off, settings,
  permissions, remove, Install from Folder...), and the stores' under Browse.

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
| `net.local` | requests to programs on this computer (`http://localhost`, `127.0.0.1`, `[::1]`) |
| `ai` | being an AI in the AI panel (`docs/ai.md`): it gets the conversation, so the files and screens the AI asks for |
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

## What works now (phases 1 and 2)

`src/plugins.{h,cpp}` (package, sandbox, which are on), `src/pluginsdialog.{h,cpp}`,
`tests/test_plugins.cpp`. In a plugin's `main.lua`:

| Call | |
|---|---|
| `studio.command{id=, title=, run=, menu=, key=}` | a command in Plugins ▸ (its name), or in the menu `menu` names ("Project"); also in the command palette. A key Studio or another plugin has already isn't taken |
| `studio.log(...)`, `print(...)` | a line in the Output tab |
| `studio.notify(text)` | the same, and in the status bar |
| `studio.later(ms, fn)` | calls `fn` once, later |
| `studio.setting(name, default)`, `studio.set_setting(name, value)` | kept between runs: texts, numbers, true or false |
| `studio.secret.set(name, value, fn)`, `studio.secret.get(name, fn)` | this plugin's keys in the system's password store |
| `studio.api`, `studio.plugin.id/name/version` | |
| `require("lib.words")` | the plugin's own `lib/words.lua` |

**Phase 2 (done 2026-12-11).** Calls that ask for something (a question, a file, the web, a
helper) return at once and answer later, through a function. `fn(nil, why)` or `nil, why`
means it didn't work.

| Call | Permission | |
|---|---|---|
| `studio.project.info()` | | `{id, name, language}`, nil without a project |
| `studio.project.files()` | `project.read` | a list of paths: source and text files, not build output |
| `studio.project.read(path)` | `project.read` | the text, unsaved changes included |
| `studio.project.open(path, line)` | `project.read` | shows it |
| `studio.project.write(path, text)` | `project.write` | true. An open file changes in its editor, as one Undo step |
| `studio.editor.file()`, `.selection()` | `project.read` | the file in front and what is selected in it |
| `studio.editor.insert(text)` | `project.write` | in place of the selection; the user saves |
| `studio.problems.set(source, {{file=, line=, level="error", message=}, ...})` | `problems` | this source's entries in Problems, in place of those before; any other level is a warning |
| `studio.on(event, fn)` | by event | see below |
| `studio.device.running()`, `.tap(x, y)`, `.key(name)` | `device` | keys: power, app1-app4, up, down, left, right, home, menu, calc, find |
| `studio.device.command(text)` | `device` | a simulator command that touches only the device (below) |
| `studio.device.screen("pics/shot.png")` | `device`, `project.write` | the screen as a PNG file in the project |
| `studio.panel{id=, title=, dock="bottom"}` | | a panel (or `"left"`, `"right"`), also in the plugin's menu |
| `studio.ask(text, {"Yes", "No"}, fn)` | | `fn(i, label)`; `i` is 0 if it was closed |
| `studio.choose_file(title, "Text (*.txt)", fn)` | | `fn(name, contents)`: the user picks, so no permission |
| `studio.http(url, {method=, headers=, body=, timeout=, stream=}, fn)` | `net`, `net.local` | `fn(status, body)`; https, or http to this computer; 16 MB at most; 30 s without an answer unless `timeout` says more. `stream(part)` gets it as it comes. Returns a request with `:stop()` |
| `studio.ai_provider{...}` | `ai` | an AI for the panel (the guide's `ai-providers.md`) |
| `studio.helper(name)` | `helpers` | starts a helper (below) |
| `studio.json.decode(text)`, `.encode(value, pretty)` | | an empty table is `{}` |

**Events:** `opened` and `saved` (`project.read`; the function gets the path), `before_run`,
`after_build` (gets `"ok"` or `"failed"`) and `before_install` (gets the card's folder) with
`build`; `project` (gets its id), `started` and `stopped` with none. A `before_...` function
that returns `false, "why"` stops it. One that fails doesn't.

**Panels:** `p:show(rows)` puts rows of widgets in it, in place of what it showed:

```lua
local p = studio.panel{id = "count", title = "Word Count"}
p:show{
  {{kind = "label", id = "total", text = "Press Count."}},
  {{kind = "button", text = "Count", on = function() p:set("total", "12 words") end},
   {kind = "check", id = "all", text = "Every file", checked = true}},
}
```

`p:open()` brings it to the front. Kinds: `label`, `button`, `field`, `password`, `text` (several lines; read only without `on`), `check`,
`list` and `choice` (`items`, `chosen`). `p:get(id)` and `p:set(id, value)`: a text, true or
false, or the chosen row from 1. `on` gets the same. 

- `tree` has `items` too, each a text or `{text =, open =, items = {...}}`; its items are numbered
  from 1 in the order they are written, those inside included.
- `picture` has a `file` of the plugin's, a `project_file` (`project.read`) or `data` (PNG, JPEG,
  BMP, PBM..., 8 MB and 4096 pixels at most), and a whole `scale`, 1 to 16; `on(x, y)` gets the pixel
  that was clicked, from 0. `p:set(id, {data = ...})` shows another. `p:get` gives "96 x 64".

**Helpers:** `plugin.json` says what to start, by system (`linux-x86_64`, `windows-x86_64`,
`macos-arm64`...) or as a `script` with its `interpreter`. It runs in the plugin's data
folder. Messages are JSON-RPC with a `Content-Length` header. `h:call(method, params,
fn)` (`fn(result, error)`; without `fn` no answer is wanted), `h:on(method, fn)` for what it
tells by itself, `h:stop()`. Its error output goes to the Output tab. Studio stops it with
the plugin.

**Files a plugin offers**, while it is on: `templates/projects/<Name>/` (an app with its
`manifest.json`, in New Project), `templates/files/<name>` (the Files dock's New from
Template) and `controls/<Name>.form` (a form made in the designer, at the end of its
Controls: placed as one group, with free names and ids). `%NAME%` and `%ID%` in a
template's text become the app's.

**What holds a plugin back.** Project paths go through the same checks as the AI tools':
nothing outside the project, hidden, built, or written from a form. Device commands are an
allow-list (`pluginMayCommand`), because some simulator commands take paths on this
computer (`screenshot`, `copydir`, `web serve`...): **a new simulator command that opens files
must never join it.** One thing to know: a plugin that may change a C or Rust app's
files can put code there that runs on the computer when the user presses Run. The same
goes for a plugin being made: it is loaded again when its files change, so whoever may change
them (another program, an AI allowed to edit without asking) decides what its helpers do.

The code: `src/pluginworld.h` (what plugins reach, an interface), `src/pluginwindow.{h,cpp}`
(Studio's side), `src/pluginextra.cpp` (the calls that answer later), `src/pluginhelper.{h,cpp}`,
`src/pluginlua.h`; `tests/plugins/` holds the tests' plugins.

## Making a plugin (phase 3, done 2026-12-11)

The app makers' guide is `sdk/docs/src/studio-plugins.md` in the OS repository ("Plugins for
Almanac Studio"; F1 on a `studio.*` name opens it). How it is built:

- **A plugin is a project** (`Project::plugin`): a folder with `plugin.json`, its name the
  id. File ▸ New Project ▸ A plugin for Almanac Studio copies `plugins/template`. Menu items
  that only make sense for apps are off (`MainWindow::appOnly_`), Project ▸ Install Plugin is
  there instead, and the package check looks for missing permissions and helper files.
- **Run** (`Plugins::tryOut`) runs it from its own folder, in place of an installed one with
  the same id. It keeps its own settings (`plugin-data/.trial/<id>/`). Studio asks once for
  each folder what it may do (`"tried"` in `plugins.json`), and again when it asks for more.
  The plugin's files are watched, so any editor's save loads it again. A version that fails
  is not tried again until a file changes. It goes on when an app is opened, and ends with
  Stop, its menu's Stop This Plugin, or Studio.
- **Tests** (`src/plugintest.{h,cpp}`): `tests/*.lua`, by `almanac-studio --run-plugin-tests
  DIR` or Run Tests. Each file runs in the plugin's own sandbox (`TestHost`, a `PluginHost`)
  with a pretend Studio (`PretendStudio`, a `PluginWorld`) and the table `test`. The plugin's
  functions run as from outside (`TestHost::outside`), and any error it logs fails the test.
  The web is always pretended (`PluginWorld::web`); helper programs really run.
- **Examples** in `plugins/examples/`, in File ▸ Open Example too: `wordcount` (a linter with
  a panel), `game-template` (a project template), `image-converter` (a helper in Python).
  `tests/test_plugins.cpp` runs their tests.
- A new `studio.*` or `test.*` call must join `pluginApiNames()` (a test compares them), the
  guide's chapter and, if it needs a permission, `checkPlugin` in `packagecheck.cpp`.

Not there yet: the `tree` and `picture` widgets, and breakpoints in a plugin.

## Sharing (phase 4, done 2026-12-11)

The formats are in the OS's `docs/store.md` ("Plugins for Almanac Studio"), the server in
`../Almanac-Store`. The code here: `src/pluginpackage.{h,cpp}` (the folder as a ZIP and back,
on `src/zipfile.{h,cpp}`), `src/pluginstore.{h,cpp}` (stores, lists, downloads),
`src/pluginbrowse.{h,cpp}` (the Browse tab).

- **Project ▸ Publish to Store...** works for a plugin too: the same dialog, account and token
  as for apps, without notes (the store shows `description` and `README.md`). The package is
  checked first. `tests/`, hidden files and `__pycache__` stay out.
- **Browse** in Manage Plugins lists the plugins of the stores the user added (**Stores...**:
  an address, then the key's fingerprint to compare). A plugin's page shows what it asks for,
  its versions and what's new; any of them installs. Programs of its own are said plainly.
- A store's list must be signed with the key it was added with, and every file must match the
  list. If not, nothing is installed and the last good list is kept.
- **Updates** come only from the store a plugin came from (`"from"` in `plugins.json`), one at a
  time or with Update All. One that asks for more waits for a yes; one that is off stays off.
  Plugins from a folder say "Not from a store".
- Studio fetches the lists when Manage Plugins opens, never by itself at start.
- Kept beside `plugins.json`: `plugin-stores.json` and `store-cache/`.
- Tests: `test_plugins` (`packing`, `store`, `publishing`) with the signed store in
  `tests/plugins/store`, made by `tests/plugins/mkstore.sh`. `publishing` also publishes to a
  real server when `ALMANAC_STORE_URL` and `ALMANAC_STORE_TOKEN` are set.

Not there yet: a project's own list of the plugins it needs.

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
2. **The first kinds** (done 2026-12-11)**.** Panels, Problems, templates and form controls, build and run
   hooks, project and editor calls, the device, helpers.
3. **Making plugins** (done 2026-12-11)**.** The Plugin project, Run to test with reload, plugin tests, the
   guide chapter, three examples.
4. **Sharing** (done 2026-12-11)**.** Publish Plugin, the Browse tab, store checks, updates.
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
