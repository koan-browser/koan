# Window sync

> Status: not on the new base; old build only (new base shares only pinned tabs across windows, [pinned-tabs](pinned-tabs.md)) · Platforms: macOS, Linux · Updated: 2026-12-06
> Code: `src/browser/window_sync/`, `src/browser/ui/views/koan_window_sync*.{h,cc}`, `patches/chrome/browser/ui/unload_controller.cc.patch`
> Related: [spaces](spaces.md), [pinned-essentials](pinned-essentials.md), [folders](folders.md), [session-restore](session-restore.md), [space-profiles](../upstream/space-containers.md), [split-view](split-view.md), [quick-window](quick-window.md), [upstream audit](../upstream/window-sync.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

Zen's window sync: every normal window of a profile shows the same Spaces, Essentials, pinned tabs and folders, so a
second window is the same workspace, not a fresh one. Plus Zen's New Blank Window, a window outside the sync. Built
for [#75](https://github.com/koan-browser/koan/issues/75) (Z7 of #161) in PRs #242-#264. Partial because normal tabs
don't sync (Zen 1.24b's default does) and split views don't sync.

## Product

- **Synced:** Spaces (create, rename, icon, theme, order, delete), Essentials, pinned tabs (pin, unpin, Essentials
  in/out, order, URL, custom label and icon), folders (name, nesting, Space, order, which pinned tabs they hold).
- **Per window:** normal tabs (Zen with `sync-only-pinned-tabs` on), active Space, folder collapse (as Zen: saved for
  new windows and restores, not applied live).
- **One page per synced tab.** One window has the live page; the others show its row (live title and icon) without
  loading anything. The window that selects the tab, or is activated with it selected, takes the page over with its
  state. Closing a window hands its pages to the window used last.
- **Closing** a synced tab closes it in every window (no Recently Closed entry there). Unpinning it, or taking it out
  of the Essentials without keeping it pinned, does the same: it stays as a normal tab where done, closes elsewhere.
- **Never synced:** private windows, popups and quick windows, New Blank Windows, an agent container's Space and tabs,
  a split view itself (a pinned split's tabs stay pinned in every window; page stays in the split's window).
- **New Window** (Cmd+N) joins with all Spaces; the Space it opened in becomes one of them and keeps its tabs. First
  window of a start keeps its own (session) Spaces; Zen's restore never adds or removes a Space.
- **New Blank Window:** no Spaces, no shared Essentials / pinned / folders, own tabs only (Zen's unsynced window).
  Comes back blank after restart and from Recently Closed.
- Departs from Zen: only pinned tabs and Essentials sync (Zen 1.24b syncs every tab); no "don't restore blank
  windows" option (Zen's `restore-unsynced-windows` off); no Settings row (Zen has "Sync only pinned tabs in
  workspaces"). Koan's folders have no icon, so none syncs.

## Flow

- Nothing to set up: on by default. No UI to turn it off; prefs only (Preferences file).
- New Blank Window: Cmd+Shift+N (macOS) / Ctrl+Shift+N (Linux), File > New Blank Window (macOS), palette "New Blank
  Window". Private window moves to Cmd+Shift+P / Ctrl+Shift+P.
- "Open Link in New Window" / Shift+click opens a New Blank Window while synced windows are open.
- With `prefer_blank_windows` on, New Window and New Blank Window swap (Cmd+N and File > New Window in a window;
  macOS's New Window with no window open stays synced).
- User doc: `docs/USAGE.md` "Every window has the same Essentials and pinned tabs", "Every window has the same
  Spaces", "New Blank Window", folders section; parity row in `docs/ZEN_PARITY.md` ("Windows share ...").

## Tech

Design ("one owner, deferred moves"), Zen source map and Chromium 158 audit:
[upstream/window-sync.md](../upstream/window-sync.md). Summary:

- **Model:** `window_sync::WindowSyncModel` (`src/browser/window_sync/koan_window_sync_model.{h,cc}`, own GN target):
  ordered Spaces, items (`ItemRecord`, kind Essential / pinned), folders (`FolderRecord`), which window has each page,
  closed set (`WasClosed()`). Pure planners `PlanSpaces` / `PlanItems` / `PlanFolders`, `AdoptSavedSpaces()`.
- **Owner:** `KoanWindowSync` (`koan_window_sync.{h,cc}`), user data on the regular `Profile`. State, not events:
  windows report full lists, model diffs, other windows marked stale, `Flush()` reconciles one window per posted task
  (never inside a `TabStripModel` notification: its release `ReentrancyCheck`). `ShouldSync()`: normal window,
  not off the record, not blank, `koan.window_sync.enabled`; client also requires Spaces on.
- **Per window:** `KoanWindowSyncClient` (`koan_window_sync_client.{h,cc}`, owned by `KoanBrowserViewController`):
  `ReportSpaces` / `ReportItems(closed)` / `ReportFolders`, `ApplySpaces` / `ApplyItems` / `ApplyFolders` /
  `ApplyFolderMembership`; reports ignored while `IsApplying()` or stale. `koan_window_sync_items.cc`: placeholders,
  `CanGivePage` / `CanTakePage` (splits), page moves.
- **Placeholder:** never-navigated `WebContents` in the live tab's container (`containers::SiteInstanceForReplacement()`);
  row from the live tab's `TabUIHelper` via `koan::AdjustTabData` -> `AdjustPlaceholderTabData`, refreshed by
  `NotifyNavigationStateChanged(INVALIDATE_TYPE_TAB)`. No live page anywhere: placeholder loads the URL in place.
- **Move:** `KoanWindowSync::MovePage`, `TabStripModel::DiscardWebContents()` source first, then target (each window
  keeps its `TabModel`); moves queued one per task, re-checked, coalesced per item.
- **Prefs** (`src/browser/koan_prefs.h`): `koan.window_sync.enabled` (true, read at window open),
  `.sync_only_pinned` (true; registered but not read: false changes nothing yet), `.state` (model, dict),
  `.open_links_in_blank_window` (true), `.prefer_blank_windows` (false).
- **Session data:** window `koan.window_sync.blank`, `koan.window_sync.spaces` (group -> id), `koan.window_sync.folders`
  (folder tokens); tab `koan.window_sync.item`. Which window has a page isn't saved.
- **Other users of sync ids:** bookmarks per Space (`koan_bookmark_spaces.cc`) keys bookmarks by window sync's
  Space ids.

Hook patches (REBASE rows "Window sync: ..."):

| Patch | Hook |
|---|---|
| `chrome/browser/ui/unload_controller.cc.patch` (+ `ui/BUILD.gn`) | `OnWindowClosing()`: `koan::OnWindowClosing()` hands pages over before `CloseAllTabs()`; no-op while quitting |
| `chrome/browser/sessions/session_restore.cc.patch` | `CreateRestoredBrowser()`: `koan::WillRestoreWindow()` so a blank window is marked before creation (file shared with [session-restore](session-restore.md)) |
| `chrome/browser/ui/browser_live_tab_context.cc.patch` | `BrowserLiveTabContext::Create()`: same, for a reopened window (shared) |
| `chrome/browser/ui/navigator/browser_navigator.cc.patch` | `GetBrowserAndTabForDisposition()` `kNewWindow`: `koan::WillOpenWindowForNavigation()` (shared with containers, [quick-window](quick-window.md)) |
| `chrome/browser/ui/tabs/tab_data.cc.patch` | existing `koan::AdjustTabData` hook; placeholder title and favicon (shared) |
| `chrome/browser/metrics/tab_stats/tab_stats_tracker.cc.patch` | playing state for adopted live pages (#347; shared with [glance](glance.md)) |

No-patch rows: New Window redirect in `koan_command_policy.cc` (`HandleNewWindowCommand`); closed-tab detection in
`KoanWindowSyncClient::OnTabStripModelChanged` (relies on `WillDeleteWebContents` and `closing_all()`).

Tests:
- `koan_unittests`: `koan_window_sync_model_unittest.cc` (24 tests: planners, adopt, folders, closed set).
- `koan_browsertests`: `KoanWindowSyncBrowserTest.CloseWinsOverAnotherWindowsChange`; blank-window tests in
  `koan_spaces_browsertest.cc` (`CloseTabOnANewBlankWindowsOnlyTabClosesTheWindow`,
  `CloseTabOnALinkWindowsOnlyBlankTabKeepsTheWindow`).
- e2e: `scripts/e2e/window_sync.mjs` (Mac suite `scripts/mac/suite/e2e.list`; folder steps skipped on macOS);
  `scripts/mac/full-flow.md` step 11. REBASE's Mac guards B1-B4, C1-C5, P1-P3 live in the #75 PR bodies, not in
  `scripts/mac/steps/`.

## Decisions

- 2026-11-10: one profile-level owner, state reconciliation in posted tasks, not event forwarding ([#242](https://github.com/koan-browser/koan/pull/242)).
- 2026-11-10: sync only Spaces, Essentials and pinned tabs (pref default true), unlike Zen 1.24b's every-tab default ([#75](https://github.com/koan-browser/koan/issues/75)).
- 2026-11-10: page moves swap `WebContents` with `DiscardWebContents()`, not tab detach/insert ([#248](https://github.com/koan-browser/koan/pull/248)).
- 2026-11-10: agent container tabs never synced ([#248](https://github.com/koan-browser/koan/pull/248)).
- 2026-11-10: New Blank Window takes Cmd+Shift+N / Ctrl+Shift+N, a normal window marked unsynced before its BrowserView exists ([#249](https://github.com/koan-browser/koan/pull/249)).
- 2026-11-11: placeholders show the live page's title and icon, nothing copied ([#258](https://github.com/koan-browser/koan/pull/258)).
- 2026-11-11: closing a synced tab closes it everywhere, without Recently Closed ([#259](https://github.com/koan-browser/koan/pull/259)).
- 2026-11-11: blank windows restore blank; `prefer_blank_windows` added; no "off" for blank restore ([#260](https://github.com/koan-browser/koan/pull/260)).
- 2026-11-11: folders sync by session token through the same model ([#261](https://github.com/koan-browser/koan/pull/261)).
- 2026-11-11: folder collapse not synced live; unpin counts as close, as Zen ([#264](https://github.com/koan-browser/koan/pull/264), [#262](https://github.com/koan-browser/koan/issues/262)).
- 2026-11-11: first synced window of a start keeps its session's Spaces, only adopts saved ids ([#283](https://github.com/koan-browser/koan/pull/283)).
- 2026-11-11: pinned tabs in a split stay synced; page stays in the split ([#290](https://github.com/koan-browser/koan/pull/290)).
- 2026-11-12: a newly pinned tab's page is live in its window at once ([#359](https://github.com/koan-browser/koan/pull/359)).
- 2026-11-12: a close is remembered so another window's report can't undo it ([#370](https://github.com/koan-browser/koan/pull/370)).
- 2026-11-30: saved folder state is limited and repaired on load, and the repair saved ([#679](https://github.com/koan-browser/koan/pull/679), [#675](https://github.com/koan-browser/koan/issues/675)).

## Open questions

- Normal tab sync (`sync_only_pinned` false) not built; no issue filed (unverified whether tracked).
- Partly restored session loses Spaces only prefs have; fix must stay compatible with `AdoptSavedSpaces()`: https://github.com/koan-browser/koan/issues/681
- Sync between Macs (different feature, sometimes confused with this one): https://github.com/koan-browser/koan/issues/484
