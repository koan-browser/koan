# Agents (OpenCode Browse in Koan)

> Status: first slice built and run on Linux (rethink/v1); macOS unbuilt · Platforms: macOS, Linux · Updated: 2026-12-06
> Code: `src/browser/koan_agent_tabs.{h,cc}` (which tabs an agent drives), `src/browser/koan_shell_events.cc`
> (`koan-agent-tabs`, the window's capturer), `shell/src/tab_strip/` (`tab.*`, `tab_group.*`, `tab_strip.*`,
> `tab_tree.ts`: the dots). No patches.
> Related: [decision](../decisions/2026-12-06-agents-on-opencode-browse.md) (proposed, agent decision, owner to review),
> [screenshots measured](../findings/agent-background-screenshots-2026-12-06.md),
> [OpenCode Browse research](../research/opencode-browse.md), old build: [agent-control](agent-control.md),
> [koan-cli](koan-cli.md) (evidence, not spec)

A local agent (Claude Code, OpenCode, Codex, any MCP client, or a shell script) uses the user's real Koan through
[OpenCode Browse](https://github.com/anomalyco/browse): background tabs of its own, read, click, type, screenshot,
while the user keeps working in their own tab. Koan ships no agent CLI or relay of its own; it adds what only the
browser can: showing which tabs an agent is in, and keeping screenshots working when the window is minimized.

## Product

- The agent runs browse's CLI or MCP server (`browse navigate <url>`, `browse snapshot --tab N`, `browse click e3 --tab
  N`, `browse screenshot --tab N`), and follows browse's own skill (its MCP instructions, served by the relay). Nothing
  Koan-specific to learn.
- Agent tabs open in the background, in a collapsed tab group "Agents" (browse's choice). The user's active tab, the
  window's focus and its minimized state never change.
- **A dot** in the theme's primary colour marks every tab an agent drives (on its favicon) and the group holding one
  (next to its count, so it shows while the group is collapsed). It grows in when an agent attaches and goes when it
  lets go; nothing animates while it shows. The user's own DevTools on a tab shows no dot.
- Screenshots of an agent's tab work with the window shown, behind other windows, or minimized.
- Approval, revocation and the rest of the trust model are browse's for now; see Open questions.

## Flow (dev, today)

1. Build browse from its repo: extension `bun install && bun run build` (`dist/`), CLI `cargo build --release -p
   browse` in `rust/` (Rust 1.95+ for `if let` guards).
2. Run Koan with `--load-extension=<browse>/dist`. The unpacked extension keeps the ID browse's relay accepts
   (`afeafocngkodbmaipcngoamamfmekgfo`, from the manifest's `key`).
3. `browse pair` prints a one-time code; the user enters it in the extension's options (Pair with a code, Connect).
   For an isolated test: `OPENCODE_BROWSER_HOME=<dir> OPENCODE_BROWSER_AUTO_UPDATE=0 OPENCODE_BROWSER_UPDATE_CHECK=0`.
4. The agent uses `browse` as with any Chromium. Verified end to end: navigate, snapshot, type, fill, click,
   snapshot shows the result, screenshot, `tabs close`; with the window minimized too.

## Tech

- **Transport** (browse's, unchanged): agent → `browse mcp` (stdio) or CLI → relay `browse serve` (HTTP, bearer
  token file) → WebSocket with an ECDH key from pairing → MV3 extension → `chrome.debugger` → the tab's
  `DevToolsAgentHost`. Chromium's extension debugger rules apply (untrusted client: no Browser domain, no local file
  reads, no other extensions' pages); browse's relay adds a CDP deny-list (`guardrails.rs`) and refuses
  `Page.bringToFront`.
- **Which tabs** (`koan_agent_tabs.cc`): a process-wide `content::DevToolsAgentHostObserver`; a tab is an agent's
  while its page host or its tab host `IsAttached()` and `DevToolsWindow::GetInstanceForInspectedWebContents()` is
  null. Notifications are coalesced into one task per burst. Any remote debugging client counts as an agent too.
- **Shell** (`koan_shell_events.cc`): per window, `koan-agent-tabs` [tab handle] on change; the tab strip keeps a set
  and sets `agent` on tab rows and group headers (`TabTree.tabIdsIn` finds a collapsed group's tabs).
- **Window keeps drawing**: while the window has an agent tab, its shell contents hold
  `IncrementCapturerCount(gfx::Size(), stay_hidden=true, stay_awake=false)`, so `WebContentsViewAura` holds a
  `VideoCaptureLock` and `DesktopWindowTreeHostPlatform` keeps the compositor visible when minimized. Released when the
  last agent tab in the window lets go, or the shell reloads. Costs nothing while the window is shown; minimized, the
  compositor draws only on damage. Why it is needed: [finding](../findings/agent-background-screenshots-2026-12-06.md).
- **Old gateway not brought back**: no socket, pairing, policy table, lease, capture path or CLI from
  `src/browser/agent` / `src/cli`. Each returns only if browse's model proves short for a reason below.

## Decisions

- 2026-12-06: agents use OpenCode Browse unchanged; Koan adds the indicator and the minimized-window capture, on
  upstream API, no patches (proposed, agent decision, owner to review). [decision](../decisions/2026-12-06-agents-on-opencode-browse.md)

## Open questions

- **How the extension ships** (Web Store, preinstalled external extension pinned to a release, component), who
  updates it, and whether Koan talks to Google for it. Owner to decide.
- **Approval is per relay, not per program**: anything holding browse's `relay-token` drives every agent tab. Enough
  for the alpha, or does Koan need per-agent approval (a fork of browse's relay, or Koan between relay and extension)?
- **Agent tabs come back as the user's after a restart**: Koan always restores tabs, and after a restart browse's
  relay no longer owns them (seen: they reopen outside the group, no dot). Next slice: don't restore them, or hand
  them back to browse.
- **Tab scope is enforced in the relay only**: the extension can attach to any tab the relay names. A browser-side
  check (only tabs the extension opened, or the user lent) would make "kept out of the user's tabs" hold.
- **Passwords**: `fill` and screenshot labels hide password values, but `eval` reads any field. Not yet addressed.
- **No Koan stop**: revoking is `browse pair --revoke`, the extension's "Close agent tabs", or disabling it. Next
  slice: the dot's menu detaches every agent client from that tab (`ForceDetachAllSessions`) or all tabs.
- Agent tabs are throttled like any background tab between calls (browse emulates focus only during a call).
- macOS: the indicator is shared code; the minimized-window capture relies on `WebContentsViewMac`'s lock, unbuilt.
