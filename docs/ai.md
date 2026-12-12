# AI help in Almanac Studio

Status: **the tool server (2026-12-11) and the AI panel (2026-12-12) are done**; what they left out
is at the end. Tested with a pretend service only: no real AI has been tried yet.
Plan agreed with the user 2026-12-11. AIs help people make apps
inside Studio. **Studio favours no AI** (user, 2026-12-11): no provider is built in, and
every AI, Claude included, connects the same way, through MCP or a plugin. Studio must
not be shaped around any one person's or company's tools.

## The idea in one paragraph

Studio already knows everything an AI helper needs: the project's files, the SDK guide,
`pda.h` and the Lua API, the Problems list, the simulated device's screen, and the
tests. So Studio offers these as **tools** an AI can use: read and change files, run the
app, look at the screen, tap it, run the tests. Then any AI can help, whether it runs in
Studio's own panel or in a program the user already has.

## Two parts

### 1. Studio as a tool server (built in)

Studio runs an **MCP server** (the Model Context Protocol, an open standard many AI
programs use to reach tools). Whatever AI program the user already has, if it speaks
MCP, connects to Studio and gets the tools below.
- Built in, because it is the part every AI uses and it needs Studio's insides. MCP is
  an open standard, not one company's, so this favours no AI.
- **Off by default.** Turned on in Preferences ▸ AI. It listens only on this computer
  (stdio through a small `almanac-studio --mcp` bridge, or a local socket with a token),
  never on the network.
- Studio shows which program is connected, and each change it makes in the Output.

### 2. The AI panel (built in; every AI behind it is a plugin)

An **AI** dock tab beside Output and Terminal: a chat about the open project, using the
same tools. The user can ask "add a settings page with a slider for the volume", "why
does this crash when I tap Save?", "write a test for the + button".
- The panel itself is built in and **knows no AI**: it shows the conversation, runs the
  tools, shows changes to accept and the cost a provider reports.
- **Every AI is a provider plugin**, Claude the same as any other: a cloud service, or a
  model running on the user's own computer. A provider plugin
  (`studio.ai_provider{...}`, plain Lua) turns the panel's messages and
  tools into its service's requests and back. Studio's code has no provider's name in
  it.
- With no provider plugin installed, the panel says so and links to the guide page that
  lists provider plugins, in no favoured order, and explains how to write one.
- One neutral message format between the panel and providers (text, pictures, tool
  calls and results, usage), documented in the plugin guide, so a provider plugin is
  small.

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

## Provider plugins (technical notes)

- The panel sends a provider: Studio's instructions (the device's rules: 240 x 240
  forms, mono first, `pda.h` and the guide's conventions; the same text the tool server
  offers as its `instructions`), the conversation, and the tool list. The provider
  streams back text, tool calls and usage.
- Keys and sign-in belong to the plugin, kept in the system's password store through the
  plugin API. Studio never ships a key or an account with any service.
- Choosing the model, and any service-specific settings, is the plugin's settings page.
- Example provider plugins, kept outside Studio's own code and treated alike: one for a
  cloud service and one for a model on the user's own computer, so both kinds are shown.

## Phases (order agreed with the user 2026-12-11)

The tool server first, then the five improvements in `docs/plugins.md`, then plugins,
then the panel (it needs plugins for its providers).

1. **The tool server** (done 2026-12-11; `record_test`, `.aiignore` and the tools that
   leave Studio were left out for now): the tools above (read-only first, then changes with Accept and
   Undo), Preferences ▸ AI, `almanac-studio --mcp`, and a guide page "Using an AI with
   Almanac Studio" (how to connect an MCP program in general, with no program favoured).
2. **The AI panel and provider plugins** (after the plugin system's phase 2, helpers):
   the panel, `studio.ai_provider`, the neutral message format, changes as comparisons,
   cost shown, keys in the password store, the two example providers.
3. **Nice extras:** "Ask AI" on a Problems entry, on a failed test's picture, and on a
   form ("lay this out for the large panel").

   Done 2026-12-12 with phase 2. It writes the question; the user sends it.

## How the panel is built (2026-12-12)

| File | |
|---|---|
| `src/aichat.{h,cpp}` | the conversation, without a window: rounds of asking and tools, Stop, Go On, usage and limits (`AiUsage`) |
| `src/aipanel.{h,cpp}` | the AI dock. `AiTranscript` shows the conversation |
| `src/pluginai.cpp` | `studio.ai_provider`, `reply:*`, `studio.secret` |
| `src/secretstore.{h,cpp}` | the password store: the keyring through `secret-tool` on Linux, Credential Manager on Windows, the keychain on macOS. `tests/secretstore/` tries the real ones on GitHub (`secretstore.yml`) |
| `src/aiignore.{h,cpp}` | `.aiignore` |
| `plugins/examples/ai-local`, `ai-service` | the two providers. Their `chat.lua` is the same file (a test compares them) |
| `tests/test_ai.cpp` | whole conversations with a pretend service |

The message format is in the guide (`os/sdk/docs/src/ai-providers.md`); it is what plugins rely on,
so change it only by adding.

- The panel uses the tool server's own tools (`McpServer::run`), so both do the same. A change
  waits for the user as long as it takes here; an MCP program gets an answer after 45 s.
- **What an AI writes can't load anything.** `AiTranscript` and the document its Markdown is read
  in answer every picture address with an empty one (`blank()`); returning nothing would let Qt
  read local files. Links open only when clicked.
- Hidden files and those in `.aiignore` are kept from every tool (`keptFromAi`), MCP programs
  included. Plugins with `project.read` are not AIs and still read them.
- It stops after 30 rounds of tools in a row, and at the monthly limit. Opening another project
  ends the conversation.
- **Keeping chats** (`aikeep.{h,cpp}`, 2026-12-12) is off until the user ticks **Chats ▸ Keep
  This Project's Chats**. They are then kept in Studio's own data folder
  (`chats/<name>-<hash>/`, readable by the user only), one JSON file each, pictures included:
  never in the project, where a package or Git could carry them along. Opened again, a chat goes
  on where it was. Deleting one, or all, removes the files.
- Each question sends the whole conversation, but only its newest 4 pictures (`toSend`).
- A tool's line links to the file the tool was given (`ai-file:<entry>`, looked up in the chat's
  own list): an answer can't write such a link to anything else.
- A plugin being made has its own keys (`trial:<folder>`), not the installed one's.

## Left out so far

- `record_test`, and tools that leave Studio (card, store, terminal).
- Trying it with real services and models.
