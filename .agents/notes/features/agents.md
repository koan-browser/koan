# Agents (OpenCode Browse in Koan)

> Status: first and second (trust controls) slices built and run on Linux (rethink/v1); macOS unbuilt · Platforms:
> macOS, Linux · Updated: 2026-12-10
> Code: `src/browser/koan_agent_tabs.{h,cc}` (which tabs an agent drives), `src/browser/koan_agent_scope.{h,cc}` (which
> tabs an extension may drive, stop, resume, lend, restore), `src/browser/koan_agent_grant.{h,cc}` (the per-tab rules,
> unit-tested in `koan_agent_grant_unittest.cc`), `src/browser/koan_shell_events.cc` (`koan-agent-tabs`,
> `koan-agents-stopped`, the window's capturer, the URL bar's agent commands), `src/browser/koan_menus.cc` (tab menu
> items), `shell/src/app.{ts,html.ts,css}` (the stopped toast), `shell/src/omnibox_commands.ts`,
> `shell/src/tab_strip/` (`tab.*`, `tab_group.*`, `tab_strip.*`, `tab_tree.ts`: the dots). Patches: `debugger_api.cc`,
> `open_tab_helper.cc`, `windows_api.cc`, `session_restore.cc`, `pref_service_builder_utils.cc` and four `BUILD.gn`
> (docs/REBASE.md, "Agent scope").
> Related: [decision](../decisions/2026-12-06-agents-on-opencode-browse.md) (proposed, agent decision, owner to review),
> [trust controls decision](../decisions/2026-12-06-agent-trust-controls.md) (agent decision, owner to review),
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
- **Agents stay out of the user's tabs**: an extension can attach `chrome.debugger` only to the tabs it opened
  (`chrome.tabs.create`, `chrome.windows.create`), the tabs a page in those tabs opened (a link to a new tab,
  `window.open`), and tabs the user lent it. Anything else is refused by the browser with a message the agent reads
  ("This tab is the user's ... ask the user to lend this one"). Other targets (workers, extension pages) are refused.
  Applies to every extension, not only browse. A tab a page opens counts only if it is new: a link that lands in a
  tab that already showed a page (an installed app's window, a switch to an open tab) leaves that tab the user's.
  `chrome.windows.create` with no URL gives the extension its one new tab (it shows the new tab page, which
  `chrome.debugger` never attaches to, so the agent navigates it first).
- **Lend**: "Let agent use this tab" in the URL bar's commands (the active tab; offered only while exactly one agent
  extension is installed, since the command doesn't name it) or "Let <extension> use this tab" in the tab's
  right-click menu. Koan records the lend and runs the extension's toolbar action on that tab, which is browse's own
  lend gesture, so browse attaches and lists the tab as `lent`. Clicking browse's own toolbar button on a user's tab
  is refused (Koan only learns of a lend through its own UI).
- **A lend is one visible session**: it starts when the user lends the tab. The extension has 60 seconds
  (`--koan-agent-lend-timeout-ms` shortens it for tests, never lengthens) to attach a client that shows the dot (on the
  tab's page host or tab host), while the tab stays on the lent origin (`url::Origin`, so subdomains and ports count as
  different origins). If it doesn't attach in time, or the tab commits another origin before it attaches, the unused
  lend ends. Once a dot-showing client is attached, the live session continues across sites (a sign-in or payment
  redirect) while the dot shows, and ends when the extension's last dot-showing client goes (any remaining frame-target
  clients of that extension on the tab are stopped too), on stop, or on a tab discard. After that the tab is the user's
  again and the agent needs a new lend.
- **Stop and resume**: "Stop agent in this tab" (URL bar command on the active tab, tab menu) and "Stop all agents"
  (URL bar, tab menu; shown whenever any tab has a grant, used or not, or an extension or remote client is attached —
  never when only the user's own DevTools window is open). Extension clients are detached the way Chrome's debugging
  bar Cancel does (`canceled_by_user`): browse forgets the tab, gives a lent tab back to the user, leaves an
  agent-opened one in its group for idle cleanup, and tells the agent "the user dismissed the browser's debugging bar"
  (browse's wording). The tab then refuses that agent until the user lends it again: nothing reattaches on its own, and
  the tab is the user's for restore too (its not-restored mark is removed from every entry). Other DevTools clients on
  the tab, its frames and its tab target (a program on the remote debugging port) are force-detached, except while the
  user's own DevTools window is open on that tab (its sessions are on the same hosts, and there is no upstream way to
  detach only the others). "Stop all agents" also stops tabs that are in no window at that moment, then **pauses**
  (disables with `DISABLE_USER_ACTION`) only agent extensions (`chrome.debugger` permission) that held a tab or had a
  client attached, so none can open new tabs at once; extensions without `debugger` (such as uBlock Origin) are never
  disabled. Their IDs are saved in the profile pref `koan.agents.paused_extensions`, the shell's toast shows
  "Agents stopped. <N> extension(s) paused.", and **Resume agents** (URL bar, tab menu) re-enables exactly those IDs
  and clears the list. Re-enabling or uninstalling one in `chrome://extensions` drops it from the list. The pairing is
  kept in the extension's storage. "Stop agent in this tab" pauses nothing. Unpairing is browse's
  (`browse pair --revoke`).
- **After a restart**, tabs an extension opened and drove are not restored (quit or crash), discarded ones included;
  the user's tabs, lent tabs, tabs where the user stopped the agent and the user's groups are. A window holding only
  agent tabs doesn't come back either.

## Flow (dev, today)

1. Build browse from its repo: extension `bun install && bun run build` (`dist/`), CLI `cargo build --release -p
   browse` in `rust/` (Rust 1.95+ for `if let` guards).
2. Run Koan with `--load-extension=<browse>/dist`. The unpacked extension keeps the ID browse's relay accepts
   (`afeafocngkodbmaipcngoamamfmekgfo`, from the manifest's `key`).
3. `browse pair` prints a one-time code; the user enters it in the extension's options (Pair with a code, Connect).
   For an isolated test: `OPENCODE_BROWSER_HOME=<dir> OPENCODE_BROWSER_AUTO_UPDATE=0 OPENCODE_BROWSER_UPDATE_CHECK=0`.
4. The agent uses `browse` as with any Chromium. Verified end to end: navigate, snapshot, type, fill, click,
   snapshot shows the result, screenshot, `tabs close`; with the window minimized too. Second slice, same way:
   attach from browse's worker to a user's tab refused; "Let agent use this tab" lends it (`browse tabs` shows
   `lent`, snapshot works); a link the agent opens in a new tab is the agent's; "Stop agent in this tab" and "Stop
   all agents" detach (`canceled_by_user`, browse drops the tabs) and reattaching is refused; after a quit, a
   `kill -9` and with an agent window, no agent tab or window comes back and the user's tabs do.

## Tech

- **Transport** (browse's, unchanged): agent → `browse mcp` (stdio) or CLI → relay `browse serve` (HTTP, bearer
  token file) → WebSocket with an ECDH key from pairing → MV3 extension → `chrome.debugger` → the tab's
  `DevToolsAgentHost`. Chromium's extension debugger rules apply (untrusted client: no Browser domain, no local file
  reads, no other extensions' pages); browse's relay adds a CDP deny-list (`guardrails.rs`) and refuses
  `Page.bringToFront`.
- **Which tabs** (`koan_agent_tabs.cc`): a process-wide `content::DevToolsAgentHostObserver`; a tab is an agent's
  (`TabShowsAgentDot()`) while an extension client is attached to its page or tab host (`TrackExtensionAgentClient()`,
  even if the user's own DevTools window is also open on that tab), or another client (remote debugging) is attached
  while `DevToolsWindow::GetInstanceForInspectedWebContents()` is null. The user's DevTools alone never shows the dot.
  `IsAgentDotHost()` is shared with `koan_agent_scope.cc` so the lend's "live while the dot shows" rule and
  `IsAgentTab()` always agree. Notifications are coalesced into one task per burst.
- **Shell** (`koan_shell_events.cc`): per window, `koan-agent-tabs` [tab handle] on change; the tab strip keeps a set
  and sets `agent` on tab rows and group headers (`TabTree.tabIdsIn` finds a collapsed group's tabs).
- **Window keeps drawing**: while the window has an agent tab, its shell contents hold
  `IncrementCapturerCount(gfx::Size(), stay_hidden=true, stay_awake=false)`, so `WebContentsViewAura` holds a
  `VideoCaptureLock` and `DesktopWindowTreeHostPlatform` keeps the compositor visible when minimized. Released when the
  last agent tab in the window lets go, or the shell reloads. Costs nothing while the window is shown; minimized, the
  compositor draws only on damage. Why it is needed: [finding](../findings/agent-background-screenshots-2026-12-06.md).
- **Scope** (`koan_agent_scope.cc`): an `AgentTabData` per tab (`WebContentsUserData` + observer) holds an
  `AgentGrant` (`koan_agent_grant.h`), its own `tabs::TabHandle` (so detaching while a tab closes never calls
  `TabInterface::GetContents()` on a closing tab), and a `base::OneShotTimer` for the 60 s unused-lend timeout
  (shortened for tests by `--koan-agent-lend-timeout-ms`, never lengthened). Each client's runner looks up the data by
  handle and ends that extension's lend when its last dot-showing client (page or tab host) goes, posting a task to
  stop any remaining frame-target clients of that extension on the tab. `DidFinishNavigation` ends unused lends on a
  primary main-frame commit whose `url::Origin` differs from the one the lend was made on; live sessions continue.
  **Discard**: a discard (`TabLifecycleUnit::FinishDiscard`; `kWebContentsDiscard`, which keeps the contents, is off
  on desktop at 159) replaces the contents; `AboutToBeDiscarded` ends all lends (stopping any remaining clients),
  copies the opener's grant to the new contents without old client counts, and `WasDiscarded` marks the copied entries
  again. Memory Saver and the other automatic discards skip a page with a
  DevTools client attached (`discard_eligibility_policy.cc`, `kDevToolsOpen`, set by `PageLiveStateDecoratorHelper`
  for page hosts, which `chrome.debugger.attach({tabId})` uses), but an explicit discard (`chrome.tabs.discard`,
  Koan's pinned-tab unload, chrome://discards) does not check, and an agent tab with nothing attached is
  discardable by every path. `OpenTabHelper::OpenTab` and
  `WindowsCreateFunction` call `OnExtensionOpenedTab()` with `ExtensionFunction::extension()` (null when a WebUI page
  calls them, e.g. chrome://bookmarks via bookmarkManagerPrivate, so that tab stays the user's and calling
  `extension_id()` never crashes, #829; `OnExtensionOpenedTab` also checks `IsInitialEntry()` so captured navigations
  are never adopted); `DidOpenRequestedURL` hands a page-opened tab the opener's
  owner; `DebuggerAttachFunction::Run` asks `MayExtensionDebug()`. Chromium already keeps an untrusted extension's
  sessions at `TargetHandler::AccessMode::kAutoAttachOnly`, so `chrome.debugger.attach` is the only door to another
  tab; auto-attached children (OOPIFs, workers) of an allowed tab stay allowed.
  **Stop all and resume**: `AnyAgentsToStop()` checks `AllData()` grants, `Clients::Get()`, and non-DevTools-window
  attached hosts on tabs (`DevToolsWindow::GetInstanceForInspectedWebContents` distinguishes the user's own DevTools).
  `ForceDetachOthers()` calls `DevToolsAgentHost::GetAll()` once per stop. `StopAllAgents()` disables only extensions
  with `APIPermissionID::kDebugger` (`DISABLE_USER_ACTION`), saves their IDs in profile pref
  `koan.agents.paused_extensions` (registered in `pref_service_builder_utils.cc`), notifies `koan-agents-stopped`
  for the shell's `#toast`, and `PausedAgentsWatcher` (`ExtensionRegistryObserver`) drops any extension the user
  re-enables or uninstalls in `chrome://extensions`. `ResumeAgents()` re-enables only the remaining IDs and clears the
  pref.
- **Stop**: each `ExtensionDevToolsClientHost` registers its `WarningUiDestroyed` (the infobar Cancel path) with
  `OnExtensionDebuggerAttached()` and holds the runner that unregisters it. Not `ForceDetachAllSessions`: that reports
  `target_closed`, which browse answers by reattaching (`debugger.ts` `recover`).
- **Restore**: when the extension that opened a tab first attaches to it, every navigation entry gets the
  `koan_agent_tab` extended info (`sessions::ExtendedInfoHandler`, registered on first use; entries saved again
  through `SessionService::UpdateTabNavigation`, new commits too). Stop removes the mark from every entry and saves
  them again the same way. `SessionRestoreImpl::ProcessSessionWindows` calls
  `DropAgentTabs()`: tabs with the mark go, the selected index follows, emptied groups (restore `at()`s every group)
  and windows go. The mark isn't cloned (a duplicate is the user's) nor restored by reopen-closed-tab.
- **Old gateway not brought back**: no socket, pairing, policy table, lease, capture path or CLI from
  `src/browser/agent` / `src/cli`. Each returns only if browse's model proves short for a reason below.

## Decisions

- 2026-12-06: agents use OpenCode Browse unchanged; Koan adds the indicator and the minimized-window capture, on
  upstream API, no patches (proposed, agent decision, owner to review). [decision](../decisions/2026-12-06-agents-on-opencode-browse.md)
- 2026-12-06: trust controls in the browser: debugger scope to opened or lent tabs, stop as `canceled_by_user`, agent
  tabs not restored, lend through the extension's action; four hook patches; no password code yet (agent decision,
  owner to review). [decision](../decisions/2026-12-06-agent-trust-controls.md)
- 2026-12-10 (#834): a lend is one visible session (60 s unused timeout, origin check on unused lends, live session
  continues across sites while the dot shows, ends when the last dot-showing client goes and stops remaining frame
  clients, ends on stop or discard); Stop makes the tab the user's for restore; a discard keeps the opener's grant and
  mark; a page-opened or extension-opened tab counts only if new; the URL bar's lend only with exactly one agent
  extension; "Stop all agents" is offered for any grant or non-user-DevTools client, pauses only `debugger` extensions,
  shows a toast, and "Resume agents" turns them back on (agent decisions, owner to review).

## Open questions

- **How the extension ships** (owner to decide). browse publishes a Chrome Web Store item and an extension zip (no
  signed CRX); it is MIT. Its relay accepts only the ID `afeafocngkodbmaipcngoamamfmekgfo`, which the zip's manifest
  `key` gives an unpacked or component load but a CRX gets only from browse's own signing key.
  - *Chrome Web Store*: the user installs it from the store; browse updates it. Costs: Koan talks to Google for the
    install and every update check (Koan turns background Google requests off), the store must be reachable from
    Koan (Helium-style base: store installs work "Helium's way"), and browse's release cadence, not Koan's, decides what
    runs inside the user's browser. Zero Koan build work.
  - *Preinstalled, pinned to a release*: Koan bundles a browse release's zip and loads it unpacked at startup (an
    `UnpackedInstaller` call from Koan code, or Chromium's external-extension loader if it can take a directory),
    keeping the ID through the manifest key. Costs: Koan must bump it with browse releases and test each; the user's
    `browse` CLI updates itself, so CLI and extension can skew (browse checks relay/extension versions); shows as an
    unpacked extension in chrome://extensions; one startup hook.
  - *Built in (component extension)*: loaded from Koan's resources through `ComponentLoader`, same ID. Costs: hidden
    from chrome://extensions and not removable by the user (Koan then owns an on/off switch, which the trust model
    needs), every browse update is a Koan release, a hook patch in the component loader.
  Agent's lean, not decided: preinstalled pinned release, off until the user turns agents on, because it keeps Google
  out and keeps what runs in the user's browser tied to a Koan release that was tested with it.
- **Passwords** (not addressed in code; agent decision, owner to review). browse's `fill` and screenshots hide
  password values and the accessibility snapshot shows them masked, but `eval` (`Runtime.evaluate` /
  `callFunctionOn`, main or isolated world) reads `input[type=password].value`. Nothing browser-side closes that:
  CDP method filtering would break `eval` and snapshots, and turning off password autofill in agent tabs (a
  one-line patch in `ChromePasswordManagerClient::IsFillingEnabled`) leaves the case that matters, a user typing a
  password during a handoff, open. Koan's default (no saved passwords) means nothing is autofilled today. Real fix is
  in Blink: hide password field values from DevTools-originated evaluation and extension isolated worlds, and don't
  let debugger-synthesized input release `PasswordValueGatekeeper`. Needs a renderer patch and a V8 inspector signal;
  next slice to scope.
- **Extensions' content scripts reach every tab**: browse holds `<all_urls>` and `scripting`, so its extension (not its
  agents through the relay) could read a user's tab with `chrome.scripting.executeScript` regardless of the debugger
  scope. Withholding host permissions for agent extensions (upstream "site access: on click") and granting them per
  agent tab would close it; unchecked how browse copes.
- **Approval is per relay, not per program**: anything holding browse's `relay-token` drives every agent tab. Enough
  for the alpha, or does Koan need per-agent approval (a fork of browse's relay, or Koan between relay and extension)?
- **Lend only through Koan**: browse's own toolbar button on a user's tab is refused (no upstream signal tells Koan the
  user clicked it). Koan's lend runs that action, so the result is the same; the button alone doesn't work.
- **Group header stop**: Webium's group header has no context menu; stop is per tab and "Stop all agents".
- **Tab menu items unverified on screen**: the native menu can't be driven over CDP; the same functions run from the
  URL bar commands, which were verified.
- **Stop all agents pauses the extension** (2026-12-10, #834): Koan's toast shows how many extensions were paused and
  "Resume agents" (URL bar, tab menu) turns them back on. Unchecked with browse itself: that it reconnects to its
  relay when turned back on.
- **Stop with the user's DevTools open** leaves a remote-debugging client attached to that tab (no upstream API to
  detach one session of a host). A remote client attached directly to a worker of the tab is not detached either.
- Agent tabs are throttled like any background tab between calls (browse emulates focus only during a call).
- macOS: the indicator and scope are shared code; the minimized-window capture relies on `WebContentsViewMac`'s
  lock, unbuilt.
