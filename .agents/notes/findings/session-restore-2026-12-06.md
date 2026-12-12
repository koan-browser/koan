---
name: session-restore-2026-12-06
description: Session restore, crash restore and unloading measured on the new base (Webium shell) on Linux, at 9 and 1201 tabs; three bugs found and fixed, what is still slow
---

# Session restore measured (2026-12-06)

`out/Koan` (M159, component dev build, `dcheck_always_on`), Linux Wayland, 16 cores, 30 GB. Driven over CDP (port
9233) with a probe extension (`tabs`, `tabGroups`) for the model; the shell's rows read from its DOM. Pages were
`file://` test pages and `data:` URLs. Memory is PSS summed over the browser's process tree. Scripts and screenshots in
`.tmp/s4-session/` (not committed).

## Fidelity

Two windows: 3 pins (2 as tiles), groups Work (blue), Read (green, collapsed) and Shop (red), compact on in one
window, a tab with back/forward history (p8 > **p20** > p21), a page scrolled to 3000 px, different active tabs.

| Case | Result |
| --- | --- |
| Clean quit (`Browser.close`), restart | identical: windows, order, active tabs, groups and collapse, pins and tiles, compact per window, history, scroll (restored once the page lays out) |
| `kill -9`, restart (after moving a tab, a new tab, a navigation, compact on in the 2nd window, 5 s before) | identical |
| New tab 0.5 s before `kill -9` | lost (upstream writes the session 2.5 s after a change) |
| New tab 3 s before `kill -9` | kept |
| Close one window, then the last | only the last comes back (Chrome's rule; the first is in Recently closed) |
| A pinned copy Koan added to a 2nd window, restart | **was** dead: renderer killed (`bad_message` 332) and a sad face when selected. Fixed (below) |

## Scale: 1201 tabs in one window

| | Before (upstream shell) | After (webview only for loaded tabs) |
| --- | --- | --- |
| Shell window exists / first paint after restart | 6.3 s / 7.0-7.4 s | 6.4 s / 7.4 s |
| Restored tabs that load | all 1201, over ~100 s | 21 (active + 20 by `BackgroundTabLoadingPolicy`) |
| Memory after restart | 17.5 GB, 1210 processes | 1.8 GB, 30 processes |
| All rows in the sidebar | ~101 s | 13-15 s |
| Crash restore (`kill -9`) | | launch window at 1.2 s, first paint 6.7 s, 1.9 GB, 31 processes, all 1201 tabs back |
| Clean quit | 10.1 s with 1200 live tabs (and a crash, below) | 7.0 s, exit Normal |

Reference: empty profile, first paint 1.7 s. Creating 1200 live `data:` tabs from an extension: 46 s, 18 GB, 1212
processes; discarding them all: 2.3 GB, 11 processes.

- The 5 s before the window shows is upstream building every tab synchronously in `StartupBrowserCreator::LaunchBrowser`.
  The time between tabs grows with the count (3.1 ms per tab for the first 150, 6.3 ms around tab 1050), mostly in
  code the trace doesn't name (Koan's tab observers are O(1) per insert). Needs a symbolized profile.
- **Sidebar responsiveness** at 1201 rows, input to next paint (Event Timing): 224-432 ms per click with the upstream
  shell, 250-550 ms now. Idle: no long tasks. Per click: hit test ~15 ms, forced style and layout ~80 ms in the
  mousedown handler, post-layout tasks ~33 ms, and per frame `Layerize` 210-310 ms over 19k layout objects. Turning off
  the rows' animations or adding `content-visibility: auto` didn't fix it. The tab list needs to be virtualized
  (`shell/AGENTS.md`), [sidebar-tabs](../features/sidebar-tabs.md). Done the same day:
  [tab list at scale](tab-list-scale-2026-12-06.md).

## Bugs found and fixed

1. **The shell loaded every restored tab.** It made a Surface Embed webview per tab; attaching one marks the tab
   visible, and `NavigationControllerImpl::SetActive(true)` loads a tab that needs reloading, so Chromium's restore
   policy never got a say. Now a webview exists only for the active tab and tabs that hold a page (core event
   "koan-tab-pages"). Proven by a shell-only experiment first (same numbers as "After").
2. **A discarded tab came back as a sad face** (Memory Saver, `chrome.tabs.discard`; only pinned tabs had a
   workaround). Surface Embed doesn't follow a discarded tab to its next page. Now its webview goes on discard and a
   new one is made when it is selected: discard then select showed the page.
3. **Pinned copies came back dead after a restart.** `AddUnloadedTab`'s entry had never held a document, so its page
   state carried document sequence number -1; restored from the session, the renderer committed it and was killed
   (`RFH_INVALID_DOCUMENT_SEQUENCE_NUMBER`). Now the entry is saved without page state. 0 kills after the fix.

## Found, not fixed (outside this feature)

- Upstream Webium: quitting while a tab drag session is open (a CDP press whose release never reaches Aura) crashes in
  `AuraInputAdapter::ReleaseInputCapture` from `~TabDragSession` (`IsPointeeAlive`). Same family as the drag CHECK in
  the [shell crash finding](shell-reload-crash-2026-12-05.md).
- ~~Upstream Webium: `tabs_api::DropTarget` keeps a dangling `raw_ptr`~~ Wrong guess: the fatal dangling-pointer
  check at exit was Koan's pinned tabs controller, fixed 2026-12-06 ([finding](exit-dangling-ptr-2026-12-06.md));
  a window close alone printed none.
- A discarded tab selected in a window that isn't the last-active one stayed blank (Chromium reloads from
  `TabLifecycleUnit::SetFocused`); seen only under CDP, where focus doesn't follow.
- Settings > Performance > "Inactive tabs appearance" promises a dotted ring the shell doesn't draw.
