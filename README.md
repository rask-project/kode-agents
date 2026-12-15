# Agents (the ACP, for Kode)

AI agents in [Kode](https://rask-project.github.io/kode/) over the Agent
Client Protocol: a conversation in Kode's panel, the agent's files and
commands answered by Kode — its edits reviewed in the diff view before they
land. The plan, stage by stage: Kode's `docs/AGENTS.md`.

Stages A0–A1: the ACP's official registry (`registry.json`), fetched after
the user's consent and cached, and the agents configured in Settings >
Plugins > Agents — each from the registry's template (with its icon) or
`<Custom>`: name, executable, arguments, environment changes. Stage A15: a
binary distribution is downloaded by Kode as the agent starts — this Mac's
build, or the folder's host's —, checked against the registry's SHA-256 and
extracted into a cache by agent and version (a host's `~/.cache/kode/agents`),
again when the registry has a new version; an npx or uvx agent with a binary
build too uses it where the runner is missing. The registry is read again
once a day.

Stage A2: the Agent page in the right panel — the folder's
sessions as tabs, with any of them (the agents listed with their icons, a
click opens one; several sessions of an agent share its process): messages (Markdown through the
Markdown plugin), thoughts, tool calls, the plan, permission requests as
buttons, Stop, past sessions; the session's settings the agent offers
(model, mode, thought level: its config options), its `/` commands
completed as they are typed, the context in use and the cost, each turn's
time and tokens (the agent's count when it tells it, else estimated; the
rate timed only while it writes).

Stage A3: Kode answers the agent's files and commands — reading
the open document as edited (else the file), its edits waiting in the page
for Accept (Review shows them in Kode's diff view; into an open document as
one undo step, else written), its commands run where the folder is, their
output in the tool call.

Stage A4: the composer's paperclip sends the document in view,
its selection or its problems along (SDK 1.11); on an `ssh://` folder the
agent runs on the host, found there by name.

Stage A5: sessions from the agent where it offers them — an
agent picked in the page starts and shows its sessions in the folder, those it
lists (`session/list`) beside the plugin's own, and New Session; a tab opens
once one is chosen. A past one
loaded with its history (`session/load`; resumed without it, `session/resume`,
by an agent that does not load), × deleting one on the agent
after asking (`session/delete`; else it only leaves the list), a closed tab freeing its session
(`session/close`), a double click on a tab renaming it (`session/set_title`,
else the plugin's title), each agent's instructions (Settings) sent as its
`systemPrompt`.

Stage A6: signing in — an agent's terminal sign-in (Claude's
subscription or Console login) run with the agent's own command in a tab of
the Konsoll plugin's terminal when it is installed (SDK 1.18's
`Workspace.runCommand()`), else in Terminal,
here or over ssh on the folder's host, Continue once it is done; its state and
account in the agent's screen (`auth/status`, `auth/status_update`), Sign Out
there (`logout`, confirmed).

Stage A7: what an agent asks the user (`elicitation/create`) as a card in the
conversation — a form from its schema (text, email, link and date fields, a
choice as radio buttons or a pop-up, numbers within bounds, a check box,
multiple choices; required fields marked, checked before Accept) or a link
opened in the browser, the card waiting for `elicitation/complete`; Accept,
Decline, Cancel; Stop cancels those still open. Qwen Code's questions, asked
as a permission, show as the same card.

Stage A8: images and audio in a prompt, for agents that take them — pasted
(⌘V), dropped on the conversation or chosen with the paperclip; a chip with the
image's thumbnail, the image under the prompt in the transcript; a large image
scaled down first, on a worker.

Stage A9: MCP servers given to the agents' sessions — Settings > Agents > MCP
Servers: stdio (a command, arguments, environment) or http and sse (a URL,
headers, a secret one in the Keychain), for all agents or some; one an agent
does not take is left out with a notice.

Stage A10: the stream's newer updates — plans by id (items or Markdown,
removed), the agent's notices in their severity's color, context compaction
(a divider, its summary), subagents as cards with their own conversation
nested under them, and a request the agent cancels closed on the page.

Stage A11: following the agent — a tool call's places are links (opened at
their line), and Follow (the eye in the tabs' bar) previews each new place of
a running call in the editor, the focus left in the conversation (SDK 1.12's
`Workspace.preview()`).

Stage A12: from the editor — Ask Agent (the editor's right-click menu,
⌘⌥⌃A) attaches the selection and focuses the composer, `@` completes the
folder's files by name (SDK 1.13's `Files::find()`), and files dropped from
the Finder or Kode's sidebar go as links.

Stage A13: a write reviewed change by change in Kode's diff view (SDK 1.14's
`Workspace.review()`: Accept or Reject above each change, then Done) — the
changes accepted written, the agent told which were left out; Undo Turn under
a turn's stats puts back every file the turn changed (its writes and the
agent's own edits), those changed since listed as not restored.

Stage A14: what waits for the user while the conversation is not
in view in an active window — a turn's end, a permission, a write to review,
a question, a sign-in — is told in Kode's status bar and by a system
notification (SDK 1.15's `Workspace.notify()`), whose click shows the session. Prompts sent
during a turn wait above the composer, editable, and go in order as turns
end; a Stop keeps them. The magnifying glass finds in the conversation: the messages holding the text,
marked (Rask's `TextMarks`, the Markdown plugin's `marked`), Return and ⇧Return through them. The share button exports the conversation as
Markdown: a new document (SDK 1.16's `Workspace.openNew()`) or a file.

How to use it: [`docs/GUIDE.md`](docs/GUIDE.md).

## Building

Against Kode's plugin SDK: the `KodeSdk-<version>-macos-arm64.tar.xz` of a
Kode release (`tools/fetch-sdk.sh <folder>` downloads the newest that fits
the manifest's `sdk`, with `gh`), or a Kode build's `sdk/` folder.

```sh
cmake -B build -G Ninja -DCMAKE_PREFIX_PATH=/opt/Qt/6.12.0/macos -DCMAKE_BUILD_TYPE=Debug \
  -DKodeSdk_DIR=/path/to/kode/build/Qt_6_12_0_for_macOS_Debug/sdk
cmake --build build
ctest --test-dir build --output-on-failure
cmake --build build --target all_qmllint
cmake --build build --target package-plugin   # build/kode-plugin-agents-0.1.0-macos-arm64.zip
```

## Running

```sh
/Applications/Kode.app/Contents/MacOS/Kode --plugin-folder "$PWD/build/plugin"
```

Settings > Plugins > Agents lists the agents configured (the registry after
the consent); the Agent page (the right panel) talks with them. The
Markdown plugin (`kode-markdown`) must be installed too: this one depends on
it.

## Releasing

Set `version` in `kode-plugin.json`, then tag it (`git tag v0.1.0 && git
push origin v0.1.0`): `.github/workflows/release.yml` builds, tests and
publishes the zip and its SHA-256 on a GitHub Release.

## Layout

- `kode-plugin.json`: the manifest; its settings page lists the agents.
- `src/Registry`: the registry's JSON as agents; `src/AgentConfig`: a
  configured agent, from a template, its arguments and environment, the
  setting's JSON (both pure, what the tests reach).
- `src/AgentRegistry`: the QML singleton — the model (`<Custom>` first), the
  fetch after the consent, the cache (the JSON and the icons, in the cache
  folder), the icons' `currentColor` replaced, rendered to PNGs on a worker.
- `src/ConfiguredAgents`: the agents configured (the plugin's settings) and
  the draft being edited, kept by Save.
- `src/SessionOptions`: config options, modes, commands, usage and a
  turn's line from the ACP's JSON (pure).
- `src/PromptContext`: a prompt's blocks with what is attached (pure).
- `src/McpServers`: the MCP servers as kept and as a session takes them
  (pure); `src/McpServerList`: Settings' list and draft, and a server's
  sign-in; `src/McpAuth`: OAuth's pieces (pure: metadata URLs, PKCE, the
  token kept); `src/McpSignIn`: one sign-in in the browser;
  `src/McpTokens`: the sign-ins renewed before a session.
- `src/Media`: an image or audio file read for a prompt, a large image scaled
  down (QtGui).
- `src/Elicitation`: an agent's form — its schema's fields and the answer
  checked against them.
- `src/SessionList`: the past sessions an agent lists, merged with the
  plugin's own; the instructions as a `systemPrompt` (pure).
- `src/SignIn`: the ways to sign in, the auth status, the script a
  terminal sign-in runs (pure).
- `src/ClientFiles`: paths, lines, edits from a diff, an output's limit
  (pure); `src/Terminal`: an agent's command (`terminal/*`).
- `src/Transcript`: a session's conversation from its `session/update`s
  (pure); `src/AgentConnection`: an agent's process for a folder and the
  ACP over its stdio, shared by its sessions; `src/Chat`: one session;
  `src/ChatTabs`: a folder's tabs, owning both; `src/Chats`: the QML
  singleton, the tabs per folder.
- `qml/SettingsPage.qml`: the registry and Add, the list, the form, the
  consent; `qml/AgentPage.qml`: the tabs and the agents to pick;
  `qml/Conversation.qml`: a tab's conversation; `qml/AgentIcon.qml`.
- `tests/`: `tst_registry` (the parsing), `tst_agentconfig`,
  `tst_transcript`, `tst_sessionoptions`, `tst_clientfiles`, `tst_chat` (against `acp-standin`, a stand-in agent).
- `tools/fetch-sdk.sh`: Kode's SDK from its releases.
- `.github/workflows/`: `ci.yml` (build, tests, qmllint, the zip as an
  artifact) and `release.yml` (a `v*` tag: the zip on a GitHub Release).