# The omnibox floats from the keyboard, opens instantly, and owns tab switching

> Date: 2026-12-05 · Status: accepted (built in part) · Decided by: owner (direction), agent (details, reviewed against values)

Owner: the omnibox has to be "really really good and powerful". From [research](../research/omnibox.md), and the
values in AGENTS.md:

- Opened from the keyboard (Ctrl+L, Ctrl+T, "+ New Tab") the bar floats as a card in the middle of the window over
  the page (Zen's geometry: fixed top anchor, no scrim); a click in the sidebar edits in place. It opens in the first
  frame with no entry animation, as Arc and Zen do: "input never waits" outranks motion here.
- Ctrl+T and "+ New Tab" create no tab until something is picked; Esc creates nothing.
- Open tabs match as "Switch to tab" without typing @tabs, and Enter on such a row switches to the tab (the shell does
  it; Chrome only switches from the row's button).
- The dropdown is drawn in the page, not Chromium's separate "unbounded" OS window.
- Commands are mixed into results. Scoring ~40 fixed commands on the shell's main thread is fine: the rule
  against main-thread scoring exists because cost grows with data, and a fixed list doesn't.
- How commands work (agent, from Zen's `ZenUBActionsProvider` and Firefox's quick actions): ">" first, or Tab on an
  empty bar, lists every enabled command, with the arrows and Enter on them; that text never goes to autocomplete
  (search suggestions). Otherwise a query of 3+ characters that doesn't look like an address shows up to three
  matches under the results, reached by Down from the last result, so a command never takes Enter from a URL. Zen's
  scorer and thresholds; rows show the shortcut. Browser commands run in the core by name from an allow-list
  (`IsCommandEnabled` hides what can't run now, e.g. "Close other tabs" with one tab); "Toggle sidebar" runs in the
  shell. Labels are English until the shell has strings.
- Tab to search: results carry their keyword ("bing.com" shows "Search Microsoft Bing"), and Tab enters keyword
  mode, as in Chrome's omnibox. The core uses Chromium's `RealboxHandler` with keyword mode turned on
  (`src/browser/koan_searchbox_handler.cc`, a subclass, since upstream enables it only in its Views-bound
  `WebuiOmniboxHandler`); the shell's searchbox keeps keyword mode itself and sends the keyword with each query.
  Tab that enters no keyword moves through the results (Shift+Tab back), so focus never leaves the bar. In keyword mode
  the bar shows upstream's chip (`cr-searchbox-input`'s `inputKeywordModel`): "Search Microsoft Bing" in the
  floating bar, the keyword ("bing.com") in the narrow sidebar bar. Narrow rows cut the description before the
  query (`shell/src/searchbox_match.ts`).
- An edit in progress survives the page loading or retitling (Webium overwrote it on every tab update); closing the
  bar drops what was typed and shows the address again.

Code: `shell/src/app.ts` (floating bar, Ctrl+T, running commands), `shell/src/webui_browser_searchbox.ts` (new-tab
mode, Enter switches, command keys and rows), `shell/src/omnibox_commands.ts` (the list and scoring),
`shell/src/searchbox_match.ts` and `searchbox_dropdown.ts` (rows: a fork of upstream's, for typing latency), `src/browser/koan_shell_events.cc` (Ctrl+T from the core, the command
allow-list), the `webui_browser_ui.cc` patch (command callbacks), patches in `webui_browser_window.cc` (Ctrl+T) and
`chrome/browser/ui/omnibox/omnibox_controller.cc` (open-tab suggestions; since 2026-12-06 the URL bar's handler
builds its own controller with the same setting, `koan_searchbox_handler.cc`).
