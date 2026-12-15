# Kode Agents — the guide

Everything the Agents plugin does in [Kode](https://rask-project.github.io/kode/)
and how to use it. The plugin talks with AI coding agents (Claude, Codex,
Gemini, OpenCode, Goose and the others in the
[Agent Client Protocol](https://agentclientprotocol.com)'s registry) in Kode's
right panel. The agent runs on your Mac, or on the host of an `ssh://`
folder; it reads and writes files through Kode, so it sees your unsaved
edits and its writes wait for you in Kode's diff view.

- [Installing](#installing)
- [Adding an agent](#adding-an-agent)
- [Signing in](#signing-in)
- [The Agent page](#the-agent-page)
- [A conversation](#a-conversation)
  - [Sending a prompt](#sending-a-prompt)
  - [What the agent does](#what-the-agent-does)
  - [Permissions and questions](#permissions-and-questions)
  - [Reviewing its writes](#reviewing-its-writes)
  - [Undo Turn](#undo-turn)
  - [The session's settings](#the-sessions-settings)
- [Following the agent](#following-the-agent)
- [From the editor](#from-the-editor)
- [Finding in the conversation](#finding-in-the-conversation)
- [Exporting a conversation](#exporting-a-conversation)
- [Past sessions](#past-sessions)
- [Notifications](#notifications)
- [MCP servers](#mcp-servers)
- [On a host](#on-a-host)
- [Commands and shortcuts](#commands-and-shortcuts)
- [Questions](#questions)

## Installing

You need a Kode with plugin SDK 1.16 and the **Markdown** plugin: this one
shows the agents' messages through it, so install Markdown first (Settings
says so otherwise).

1. In Kode, open **Settings > Plugins**.
2. Under **Available**, press **Install** beside **Agents**. Kode downloads
   the release, checks its size and SHA-256 against the signed plugins
   index, and loads it.

Or download `kode-plugin-agents-<version>-macos-arm64.zip` from the
[releases](https://github.com/rask-project/kode-agents/releases) and use
**Install from File** in the same page.

## Adding an agent

Open **Settings > Plugins > Agents**. The first time, the plugin asks
whether it may read the ACP's registry (a JSON file on the protocol's CDN,
read again once a day); without it you can still add agents by hand.

Press **+** and choose one from the registry, or **&lt;Custom&gt;** for any
program that speaks the ACP. Each agent has:

- **Name**: as the page shows it.
- **Executable** and **Arguments**: filled in from the registry. An agent
  distributed through npm or PyPI runs with `npx` or `uvx` (you need Node.js
  or uv for those); one distributed as a program is **downloaded by Kode**
  when it first starts, checked against the registry's SHA-256 and kept in
  Kode's cache by version (on a host, in `~/.cache/kode/agents`), again
  when the registry has a newer one. An agent offered both ways (Claude)
  uses the program where `npx` is missing.
- **Environment**: variables set or removed for it (`NAME=value`, `-NAME`).
- **Instructions**: sent to the agent at the start of each session, where it
  takes them.

**Save** keeps it. An agent's icon and its registry entry come along.

## Signing in

Each agent signs in its own way. When it needs to, its screen in the page
shows how: a button that signs in directly, or one that opens **Terminal**
with the agent's own sign-in command (Claude's subscription or Console
login, OpenCode's providers…). Finish there, come back and press
**Continue**.

An agent that tells its state shows it under its name (**Signed in ·
account**, **Signed out**), with **Sign Out** beside it. One that does not
(OpenCode runs without signing in) keeps its ways to sign in behind the
person button beside its name.

## The Agent page

**View > Panel Pages**, or the sparkles in the right panel's bar, shows the
Agent page for the window's folder.

- With no session open, it lists the agents you configured; a click starts
  one and shows its sessions in the folder (those the agent keeps, and the
  plugin's own) with **New Session**.
- Each session is a tab; several sessions of one agent share its process.
- The bar above the tabs: **Follow** (the eye), **Find** (the magnifying
  glass), **Export** (the share button) and the tabs' list.

## A conversation

### Sending a prompt

Type in the composer at the bottom; **Return** sends, **⇧Return** adds a
line.

- **`/`** completes the agent's commands as you type.
- **`@`** completes the folder's files by name; the file goes as a link.
- The **paperclip** attaches the document in view, its selection or its
  problems; files and images dropped on the conversation (from the Finder
  or Kode's sidebar) or pasted (⌘V) go along, for agents that take them.
- While the agent works, the send button is **Stop**. A prompt sent
  meanwhile waits above the composer (edit it, send it now, or remove it)
  and goes when the turn ends.

### What the agent does

The conversation shows the agent's messages (Markdown, with math and
diagrams drawn), its thoughts (folded), its tool calls with their output,
its plan, notices and subagents (each a card with its own conversation).
Under each turn: its time, tokens and cost where the agent tells them.

Select text across a message, drawings included, and **⌘C** copies it as
it reads: inline code without its backticks, a code block without its fences
(its Markdown goes along for the apps that take it).

### Permissions and questions

When the agent asks before acting, the request shows in the conversation
with the agent's choices as buttons (allow once, always, reject…) and, for
a write, **Review**. A question (a form
or a link) shows as a card: fill it in and **Accept**, or **Decline**.

### Reviewing its writes

A file the agent writes waits in the conversation with **Accept** and
**Review**. Review opens Kode's diff view: **Accept** or **Reject** above
each change, **Accept All**, **Reject All**, then **Done**. The changes you
accepted are written (into the open document as one undo step, else to the
file), and the agent is told which ones you left out.

A mode that lets the agent write without asking (Qwen Code's and Gemini
CLI's YOLO or auto-edit, Claude Code's Accept Edits or Bypass Permissions,
Codex's Full Access) skips the review: its writes are made at once.

### Undo Turn

Under a turn's line, **Undo Turn** puts back every file that turn changed,
its writes and the edits the agent made itself. Files changed since are
listed and left alone.

### The session's settings

Above the composer: the model, the mode and the thinking level, as the
agent offers them, and how much of its context is in use.

## Following the agent

A tool call's places are links: a click opens the file at its line. With
**Follow** (the eye) on, each place a running call reaches shows in the
editor as a preview, while the focus stays in the conversation.

## From the editor

**Ask Agent** (the editor's right-click menu, ⌃⌥⌘A) attaches the selection
to the current session and puts the caret in the composer.

## Finding in the conversation

The magnifying glass shows a find bar above the messages: the matches are
marked, **Return** and **⇧Return** go through them, with case and regular
expression options. ⌘F stays the editor's.

## Exporting a conversation

The share button: **Open as New Document** (the conversation as Markdown,
unsaved) or **Save as Markdown…**.

## Past sessions

A session closed stays in the agent's list: pick the agent in the page and
choose it to load it with its history (or resume it, for agents that cannot
load). Double-click a tab to rename it; **×** beside a past session deletes
it on the agent, after asking.

## Notifications

When the conversation is not in view in an active window, what waits for
you (a turn's end, a permission, a write to review, a question, a sign-in)
shows in the status bar and as a system notification. Clicking it brings
the session back.

## MCP servers

**Settings > Plugins > Agents > MCP Servers** gives MCP servers to the
agents' sessions: a command (stdio) or a URL (http, sse) with headers, a
secret one kept in the Keychain; for every agent or some.

A server that asks for a sign-in (OAuth, as Atlassian's Jira and
Confluence): save it, then **Sign In…** opens the browser. Kode signs in once
and gives the sign-in to every agent, on a host too, renewing it before each
new session.

## On a host

In an `ssh://` folder the agent runs on the host: Kode finds its program
there (`npx`, `uvx` or the one it downloads for the host's system), its
files and commands are the host's, and a terminal sign-in runs over ssh.

## Commands and shortcuts

| Command | Shortcut | Where |
| --- | --- | --- |
| Ask Agent | ⌃⌥⌘A | the editor's right-click menu |
| Send | Return | the composer |
| New line | ⇧Return | the composer |
| Next / previous match | Return / ⇧Return | the find bar |
| Copy | ⌘C | a message's selection |

## Questions

**The agent does not start.** Its screen says why: `npx` or `uvx` missing,
the program not found, or what the agent printed. Settings shows each
agent's executable as found.

**Where are the programs Kode downloads?** In Kode's cache,
`~/Library/Caches/rask-project/Kode/plugins/agents/binaries/<agent>/<version>`
(on a host, `~/.cache/kode/agents`). Delete the folder to download again.

**Does my code go anywhere?** Only to the agent you run, and from it to
its provider, as with the agent alone. The plugin reads the registry from
the ACP's CDN after you agree, and downloads the agents you choose from
their own releases.
