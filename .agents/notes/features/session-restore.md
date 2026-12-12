# Session restore, unloading, closing unused tabs

> Status: built on the new base (rethink/v1), Linux verified · Platforms: macOS, Linux · Updated: 2026-12-10
> Code: `src/browser/koan_session_defaults.{h,cc}` (restore by default, restore after a crash, no profile picker at
> start), `src/browser/koan_window_placement*` (the picker on a visible screen), `src/browser/koan_shell_events.{h,cc}`
> ("koan-tab-pages"), `shell/src/content_region.ts` (a webview only for tabs that hold a page), `src/browser/koan_pinned_tabs.cc`
> (`AddUnloadedTab`: no page state), `src/browser/koan_agent_scope.h` (agent tabs not restored); patches
> `chrome/browser/prefs/session_startup_pref.cc`, `chrome/browser/ui/startup/infobar_utils.cc`, `chrome/browser/sessions/session_restore.cc`,
> `chrome/browser/prefs/browser_prefs.cc`, `chrome/browser/ui/views/profiles/profile_picker_view.cc`
> Related: [decision: restore, unload, auto-close](../decisions/2026-12-06-session-restore-unload.md) (agent decision, owner to review),
> [always restore](../decisions/2026-12-05-always-restore-tabs.md), [finding: measured](../findings/session-restore-2026-12-06.md),
> [pinned-tabs](pinned-tabs.md), [compact-mode](compact-mode.md), [agents](agents.md), [sidebar-tabs](sidebar-tabs.md),
> [shell reload and crash](../findings/shell-reload-crash-2026-12-05.md)

Koan is the browser left open all day with hundreds or thousands of tabs. After a quit, a crash or a power cut, every
window comes back as it was, and coming back costs no more than the tabs the user actually looks at. Losing someone's
tabs ends the product, so this is Chromium's session machinery, used as is, with Koan only making sure its own shell
and pins don't break it.

## What the user gets

- **Restart and crash bring everything back, without asking**
  ([decision](../decisions/2026-12-05-always-restore-tabs.md)): every window, tab order, the active tab, tab groups
  (title, colour, collapsed), pinned tabs and tiles, compact mode per window, each tab's back/forward history and
  scroll position. Settings > On startup can still change it.
- **Several profiles: every profile's windows come back**, not Chromium's profile picker
  ([decision](../decisions/2026-12-10-no-profile-picker-on-start.md)). The picker opens from "Manage Koan profiles";
  ticking its "Show on startup" shows it at every start, always wholly on a screen, with Koan's logo.
- **Restored tabs stay unloaded until needed**: Chromium's restore policy loads the active tab and at most 20
  background tabs (most recently used first, only while free memory allows, none unused for 30 days); every other
  tab loads when it is selected. Unloaded pinned rows are greyed ([pinned-tabs](pinned-tabs.md)); other rows look
  the same loaded or not.
- **Unloading is Chromium's**: Memory Saver (Settings > Performance, off by default as in Chromium), "Always keep
  these sites active", `chrome://discards`, extensions' `chrome.tabs.discard`. A discarded tab reloads when selected.
  Closing a pinned tab sends it home and unloads it ([pinned-tabs](pinned-tabs.md)).
- **Agents' tabs don't come back** after a restart ([agents](agents.md)).
- **Restored pages load filtered**: their network loads wait until the profile's uBlock Origin is ready, at most
  10 s ([ublock](ublock.md), "Start-up hold"); the window and the tab list show at once.
- **No "close tabs I haven't used"** and no "Unload tab" command in this version
  ([decision](../decisions/2026-12-06-session-restore-unload.md)).

## How it works

- **Upstream does the restore.** `SessionService` writes the session (commands batched, written 2.5 s after a
  change), `SessionRestore` rebuilds windows, tabs, groups, pinned state and history, the vertical tab strip's
  collapse state rides in the window's session data (`VerticalTabStripStateController::kCollapsedKey`, so compact
  mode per window comes back with no Koan code), and `BackgroundTabLoadingPolicy` (performance_manager) loads
  background tabs. Koan's hooks: restore by default and restore after a crash without the bubble
  (`koan_session_defaults.cc`, patches `session_startup_pref.cc`, `infobar_utils.cc`), and dropping agent tabs
  (`session_restore.cc` patch, `koan::DropAgentTabs`).
- **Several profiles at start.** `ProfilePicker::GetStartupMode()` shows the picker for more than one profile when
  Local State's `profile.show_picker_on_startup` is on (Chromium's default). Koan's default is off
  (`koan::SetLocalStatePrefDefaults`, called at the end of `RegisterLocalState()`), so `StartupBrowserCreator` opens
  each profile in `profile.last_active_profiles` and each restores its own session. When the picker does show,
  `koan::MoveOntoVisibleScreen` (from `ProfilePickerView::Init`) moves it wholly onto a screen if no screen holds it.
  On the Mac, `ShownScreens()` filters `NSScreen.screens` by `CGGetActiveDisplayList` to exclude sleeping or inactive
  displays that `ScreenMac` (`CGGetOnlineDisplayList` + `NSScreen.screens`) keeps. Why the picker landed at x = -1302
  on the Mac (#864) is an unconfirmed hypothesis: `ScreenMac` is rebuilt on relaunch and `GetMatchingScreen` reads
  `NSScreen.screens` live, so `CGGetActiveDisplayList` covers an inactive/sleeping display still listed by AppKit, but
  not a phantom or virtual display that macOS still reports as active; only a Mac run after unplugging an external
  monitor can confirm it.
- **The shell keeps a webview only for tabs that hold a page, and the active tab.** A Webium tab is shown through a
  Surface Embed `<cr-tab-webview>`; attaching one makes the tab visible, and a visible tab that needs loading loads
  (`NavigationControllerImpl::SetActive`). Upstream's shell made one per tab, so every restored tab loaded and the
  restore policy did nothing (1201 tabs: 17.5 GB, 1210 processes). And Surface Embed doesn't follow a tab through a
  discard: its webview showed a sad face when the tab reloaded. So the core tells the shell which tabs hold a page
  (`ShellEventsHandler::CheckLoaded`, "koan-tab-pages" `{loaded, unloaded}` by handle, only changes, every tab on
  connect; "holds a page" is `koan::IsTabUnloaded()` negated: not discarded and not waiting to reload), and
  `content_region.ts` makes a webview for the active tab and for loaded tabs, drops it when the tab is unloaded,
  and makes a new one when an unloaded tab is selected. This replaces the pinned-only `reattachTab` path.
- **Koan-made pinned copies carry no page state.** `PinnedTabsController::AddUnloadedTab` builds a navigation entry
  that never held a document; its page state had unset sequence numbers (-1), which the session saved, and after a
  restart the renderer committing it was killed (`bad_message` 332, `RFH_INVALID_DOCUMENT_SEQUENCE_NUMBER`): a pinned
  tab that came back dead. It now saves an empty page state, which restore builds from the URL, as upstream does for
  any entry without one. Profiles saved before the fix keep the bad entries for those copies.

## Measured (Linux, dev build, 2026-12-06)

Full numbers and method: [finding](../findings/session-restore-2026-12-06.md). In short: two windows with pins,
tiles, groups (one collapsed), compact on in one, history and a scrolled page come back identical after a clean quit
and after `kill -9`. A tab opened 0.5 s before `kill -9` is lost, 3 s before is kept (upstream's 2.5 s write delay).
1201 tabs: 1.8 GB and 30 processes after restart (was 17.5 GB, 1210), window painted at 7.4 s (1.7 s for an empty
profile; the 5 s is upstream building 1201 tabs before showing the window), clean quit 7.0 s. Still slow at that
size: a click in the sidebar takes 250-550 ms to paint (the tab list, [sidebar-tabs](sidebar-tabs.md)).

## Open questions

- Sidebar at 1000+ tabs: every row is in the DOM and every frame re-layerizes them; needs the virtualized list
  `shell/AGENTS.md` asks for (owner: sidebar-tabs).
- Upstream restore builds every tab before the window shows, at a per-tab cost that grows with the tab count
  (3 ms to 6.3 ms per tab over 1201): 5 s before first paint. Not Koan code; needs a symbolized profile to say more.
- Crash loop: a page that crashes the browser process on restore crashes it on every start (no guard; risk accepted
  in the [decision](../decisions/2026-12-05-always-restore-tabs.md)).
- Memory Saver's "Inactive tabs appearance" (a dotted ring on discarded tabs' icons) isn't drawn by the shell.
- Multi-window: a discarded tab selected in a window that isn't the last-active one stayed blank under CDP (Chromium
  reloads it from `TabLifecycleUnit::SetFocused`, which follows the focused window); not checked with real input.
- macOS: unbuilt; the same code paths, nothing platform-specific.
- No automated test: the webview policy and the pinned page state are verified by hand over CDP only.

## Before the rethink

The old build (Views shell, `develop`) kept its own per-tab and per-window session data with restore hook tables,
patched restore to load nothing in the background, turned Memory Saver and tab freezing on, had Unload Space, a
crash-loop guard, macOS Dock reopen, and opt-in auto-close with its own closed-tab list. It lost sessions
([#676](https://github.com/koan-browser/koan/issues/676), [#681](https://github.com/koan-browser/koan/issues/681)),
grew its session file to 719 MB at 5000 tabs ([#670](https://github.com/koan-browser/koan/issues/670)) and hung at
1000+ tabs ([#674](https://github.com/koan-browser/koan/issues/674): 2000 tabs, quit 47 s, restore 17 s). Its note:
`git show develop:.agents/notes/features/session-restore.md`; auto-close design: [upstream/tab-auto-close.md](../upstream/tab-auto-close.md).

## Decisions

- 2026-12-05: restore on restart and after a crash without asking (owner) ([decision](../decisions/2026-12-05-always-restore-tabs.md)).
- 2026-12-06: agent decision, owner to review: upstream's restore policy, not on-demand; a webview only for tabs that
  hold a page; Memory Saver stays off by default; no Unload command; closing unused tabs dropped for now
  ([decision](../decisions/2026-12-06-session-restore-unload.md)).
- 2026-12-10: agent decision, owner to review: with several profiles a start reopens their windows; the profile
  picker only when the user ticks "Show on startup"; the picker always on a visible screen, with Koan's logo
  ([decision](../decisions/2026-12-10-no-profile-picker-on-start.md)).
