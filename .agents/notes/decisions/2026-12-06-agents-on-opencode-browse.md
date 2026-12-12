# Agents drive Koan through OpenCode Browse unchanged; Koan adds only what a browser can

> Date: 2026-12-06 · Status: proposed (agent decision, owner to review) · Decided by: agent, on the owner's work order
> ([owner answers](2026-12-06-owner-answers-leftovers-order.md) item 3: "agents, CLI first, built on OpenCode Browse's
> own resources (its CLI and its skill) as far as possible"; screenshots without bringing the tab or window forward)

- **Transport is browse's own, unchanged**: the `browse` CLI/MCP server and its relay (`browse serve`, 127.0.0.1:19988)
  talk to browse's MV3 extension over a paired WebSocket; the extension drives tabs with `chrome.debugger` (raw CDP).
  Koan runs the extension like any Chromium does. No Koan relay, no Koan CLI, no remote-debugging port, no fork of
  browse. Checked: browse's relay drives Chromium only through the extension (its direct drivers are WebDriver BiDi,
  Firefox only), so "unchanged CLI" means "browse's extension in Koan" (research note path 1).
- **Koan adds what an extension can't, in the browser, on upstream API**, and nothing of the old gateway
  (`src/browser/agent/`, its policy table, socket, pairing, lease) comes back for now:
  - **Visible while acting**: a dot on every tab a DevTools client other than the user's own DevTools drives, and on
    the tab group holding one (browse folds its "Agents" group away). Webium shows no "started debugging" infobar,
    so without this nothing in Koan says an agent is in a tab. Source: `DevToolsAgentHostObserver`, no patch.
  - **Screenshots of a background tab in a minimized window**: while an agent drives a tab in a window, the window's
    shell contents hold a hidden capturer, so the window keeps drawing when minimized. Upstream already makes
    `Page.captureScreenshot` work on a hidden tab in a shown window; minimized, it never returned (measured:
    [finding](../findings/agent-background-screenshots-2026-12-06.md)). `WebContents::IncrementCapturerCount`, no patch.
- **Approval stays browse's pairing** for now: the user enters a one-time code from `browse pair` / `browse install`
  in the extension's options. That approves a relay on this computer, not a program: any process of the user that
  can read browse's `relay-token` drives every agent tab. The old build approved each program; getting that back
  means Koan standing between the relay and the extension, which is a fork of browse. Owner to decide whether
  pairing is enough for the alpha.
- **How the extension gets into Koan is open** (dev: `--load-extension` of a checkout's `dist/`, which keeps the ID
  browse's relay accepts). Options for users: the Chrome Web Store if Koan installs from it; Koan preinstalling a
  pinned release as an external extension; a component extension. Each decides who updates it and whether Koan talks
  to Google for it. Owner to decide.

Why: the owner asked to build on browse's own resources; browse already has the tool surface, MCP reach to 30+
agents, the skill and the installer. The old build's gateway cost dozens of hook patches and never got CI-tested
([agent-control](../features/agent-control.md)). Everything Koan adds here is a call to public content API in Koan's
own code; the patch layer does not grow.

Later: the second slice moved scope, stop and restore into the browser and added hook patches
([trust controls](2026-12-06-agent-trust-controls.md)); "the patch layer does not grow" held for this slice only.

Consequence / code: `src/browser/koan_agent_tabs.{h,cc}`, `src/browser/koan_shell_events.cc` (`koan-agent-tabs`, the
capturer), `shell/src/tab_strip/` (dots). Feature note: [agents](../features/agents.md). Open trust gaps (agent tabs
restored as user tabs after a restart, `eval` reads password fields, relay-only tab scope, no Koan stop button) are in
the feature note's Open questions.
