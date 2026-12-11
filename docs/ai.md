# AI help in Almanac Studio (plan)

Status: **plan only, nothing built yet** (user, 2026-12-11). The user wants AIs such as
Claude to help people make apps inside Studio. Built in, or as a plugin: this page
proposes which part goes where.

## The idea in one paragraph

Studio already knows everything an AI helper needs: the project's files, the SDK guide,
`pda.h` and the Lua API, the Problems list, the simulated device's screen, and the
tests. So Studio offers these as **tools** an AI can use: read and change files, run the
app, look at the screen, tap it, run the tests. Then any AI can help, whether it runs in
Studio's own panel or in a program the user already has.

## Two parts

### 1. Studio as a tool server (built in)

Studio runs an **MCP server** (the Model Context Protocol, an open standard many AI
programs use to reach tools). The AI program the user already has, such as Claude Code,
Claude Desktop or another MCP client, connects to Studio and gets the tools below.
- Built in, because it is the part every AI uses and it needs Studio's insides.
- **Off by default.** Turned on in Preferences ▸ AI. It listens only on this computer
  (stdio through a small `almanac-studio --mcp` bridge, or a local socket with a token),
  never on the network.
- Studio shows which program is connected, and each change it makes in the Output.

### 2. The AI panel (built in, the AI behind it chosen by the user)

An **AI** dock tab beside Output and Terminal: a chat about the open project, using the
same tools. The user can ask "add a settings page with a slider for the volume", "why
does this crash when I tap Save?", "write a test for the + button".
- Built in for **Claude** through the Claude API, with the user's own sign-in or key.
- **Other AIs through plugins:** a plugin's helper program can answer for another
  provider or for a model running on the user's own computer (the plugin API's
  `studio.ai_provider{...}`). So the panel isn't tied to one company, and nothing
  else in Studio changes.

## The tools

| Tool | Does |
|---|---|
| `project_info` | the project's id, name, language, panel, files, pda.h revision |
| `read_file`, `list_files`, `search` | read the project (Find in Files' code) |
| `write_file`, `edit_file` | change files: shown as a change to accept or undo (below) |
| `problems` | the Problems list: check errors, linters, build errors |
| `guide`, `api` | search the SDK guide and the `pda.*` / `pda.h` reference |
| `form_read`, `form_edit` | a form's controls as data; add, move or change controls |
| `run`, `stop`, `build` | run the app on the simulated device; build C and Rust |
| `screenshot` | the device's screen as a picture (the AI sees what the user sees) |
| `tap`, `key`, `type`, `device_command` | use the device (time, battery, panels...) |
| `output` | the app's printed output and errors since the last run |
| `tests`, `run_tests`, `record_test` | the app's tests and their results |

## Staying in control

- **Changes are offered, not forced.** A changed file opens as a comparison with Accept
  and Undo; Accept All for a batch. Settings can allow changes without asking, per
  project.
- **Asks before acting** for the things that leave Studio: installing to a card,
  publishing to the store, running programs in the Terminal. Those tools are off unless
  the user turns them on.
- **Only the open project.** Tools can't read outside it, the same limit as plugins'
  `project.read`.
- **What gets sent.** The panel says plainly that the project's files and screenshots
  the AI asks for go to the AI's company. Files can be left out (`.aiignore`, like
  `.gitignore`). Keys are kept in the system's password store, never in the project.
- **Cost.** The panel shows what each conversation used, and a monthly limit can be set.

## Claude in the panel (technical notes)

- Raw HTTPS to the Claude API from Qt (`QNetworkAccessManager`): there is no official
  SDK for C++. Streaming replies, tool use with Studio's tools, adaptive thinking.
- Model: **Claude Opus 5.5** (`claude-opus-5-5`) by default, chosen in Preferences ▸ AI.
- Sign-in: the user's own Claude Console account (`ant auth login` once on this
  computer, which Studio can read) or an API key pasted into Preferences. Studio never
  ships a key of its own.
- A system prompt from Studio with the device's rules (240 x 240 forms, mono first,
  `pda.h` and the guide's conventions), cached between turns to keep it cheap.

## Phases

1. **The tool server:** the tools above (read-only first, then changes with Accept and
   Undo), Preferences ▸ AI, `almanac-studio --mcp`, and a guide page "Using an AI with
   Almanac Studio" (how to connect Claude Code and others).
2. **The AI panel with Claude:** chat, streaming, tool use, changes as comparisons, cost
   shown, keys in the password store.
3. **Other AIs as plugins:** `studio.ai_provider`, needs the plugin system's phase 2
   (helpers); an example plugin for a model running locally.
4. **Nice extras:** "Ask AI" on a Problems entry, on a failed test's picture, and on a
   form ("lay this out for the large panel").

## Still to decide (user)

- Order: before plugins, after them, or the tool server early (it is useful on its own
  with Claude Code, which the user already uses).
- Whether the panel's Claude support is built in (proposed) or also a plugin.
- `docs/licensing.md` in the OS repo: the AI providers' terms for a commercial Studio,
  and what users' data is sent where.
