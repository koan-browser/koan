# Session restore, memory and power

> Status: built (Dock reopen macOS only; scale and damaged-file bugs open) · Platforms: macOS, Linux · Updated: 2026-12-05
> Code: `src/browser/ui/views/koan_session_data.*`, `koan_crash_restore.*`, `koan_session_titles.*`, `koan_tab_auto_closer.*`, `koan_tab_unload.*`, `koan_tab_strip_batch.*`, `src/browser/koan_tab_auto_close.*`, `src/browser/ui/cocoa/koan_session_reopen.*`, `patches/chrome/browser/sessions/*`, `patches/chrome/browser/ui/browser_tabrestore.cc.patch`, `patches/chrome/browser/ui/browser_live_tab_context.cc.patch`
> Related: [spaces](spaces.md), [pinned-essentials](pinned-essentials.md), [folders](folders.md), [window-sync](window-sync.md), [library](library.md), [space-profiles](../upstream/space-containers.md), [sidebar-tabs](sidebar-tabs.md), [upstream audit: tab auto-close](../upstream/tab-auto-close.md), `docs/PERFORMANCE.md`
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

Koan keeps the user's windows, Spaces and tabs across restarts, crashes and a closed last window, the way Zen does, while
staying light: restored tabs stay unloaded until opened, hidden tabs are unloaded or frozen, and (opt-in) unused tabs close
on their own. Also the shared per-tab / per-window session store every Koan feature persists through.

## Product

- **Continue where you left off is the default** (Zen's `browser.startup.page=3`). Settings > On startup can change it.
- **Tabs restore on demand**: only the visible tab loads after a restart; others load when opened (Zen's
  `restore_on_demand`; Chromium loads 4 to 20). Unloaded rows keep their saved title and icon, also after a crash.
- **Crash restore without asking** (Zen). First crash: session comes back silently, each Space once, launch URL in the
  Space the user was in. A second crash within a minute of that restore shows Chromium's "Restore pages?" bubble (Firefox's
  `max_resumed_crashes=1`), so a session that crashes Koan can't loop. Private/Guest windows keep the bubble.
- **Dock click after last window closed** (macOS) brings that window back with its Spaces and tabs (Zen drops Firefox's
  "pinned tabs only" branch). Only when On startup restores the last session; else a new window.
- **Memory Saver on** (balanced, 4 h hidden); Chromium ships it off. **Background tab freezing on**: all but the 5 most
  recently used; never pinned tabs or tabs that played audio in the last hour. Koan addition, not Zen.
- **Unload Space / Unload All Other Spaces**: skips tabs already unloaded, on screen or in use as Memory Saver sees it,
  and says how many stayed loaded. A tab's Unload and a folder's Unload All Tabs go through the pinned-tab unload (owner
  [pinned-essentials](pinned-essentials.md)).
- **Close tabs I haven't used for** (Arc's auto-archive, #482; Zen has none). Off by default. Never closes Essentials,
  pinned tabs, folder tabs, the tab each Space shows, a Space's empty tab, agent tabs, tabs in use, or half a split. Never
  empties a Space. Never in private windows. Closed tabs go to Koan's own list in the Library, not ⌘⇧T's.
- **Bulk changes stay usable at 1000+ tabs** (Clear, Delete Space, quit, restore): work per tab event must not grow with
  tab count.

## Flow

| Surface | What the user does / sees |
|---|---|
| Restart | Windows, Spaces, shown Space, selected tab come back; other tabs unloaded with titles |
| Crash / kill -9 | Next start restores silently; second crash within 60 s: "Restore pages?" bubble |
| Dock icon (macOS), no window open | Last closed window returns. Linux: n/a |
| Space menu / Library Spaces card | Unload Space, Unload All Other Spaces; toast counts kept tabs |
| Tab context menu, pinned tab dash | Unload (see [pinned-essentials](pinned-essentials.md)) |
| Settings > Tab Management > Performance | "Freeze background tabs…" (local state), "Close tabs I haven't used for": Never / 12 h / 24 h / 7 d / 30 d |
| Settings > Performance | Chromium's Memory Saver, energy saver, "always keep these sites active" |
| First auto-close | Toast "… will close soon. Closed tabs are in the Library's History." + Settings button, 10 s; nothing closes until next check |
| Library > History > Filter > Closed tabs | Auto-closed tabs (120 days, max 500) merged with recently closed; click reopens in its Space and profile |
| `chrome://flags` | `#koan-restore-tabs-on-demand`, `#koan-freeze-background-tabs` |
| Testing | `--koan-auto-close-tabs-after=<seconds>` (shortens any set time, never Never) |

## Tech

**Upstream base.** Chromium `SessionService` / `SessionRestore` (SNSS session files), `TabRestoreService` (25 entries,
⌘⇧T), `BackgroundTabLoadingPolicy`, performance_manager (`DiscardEligibilityPolicy`, `TabLifecycleUnitExternal`,
`InfiniteTabsFreezing`), `ExitTypeService`. Auto-close design and hard cases: [../upstream/tab-auto-close.md](../upstream/tab-auto-close.md).
Freezing and Memory Saver detail: `docs/PERFORMANCE.md`.

**Session store** (`koan_session_data.h`). Per-tab: Chromium per-tab extra data in `KoanTabSessionData` (WebContentsUserData,
copied on `AboutToBeDiscarded`). Per-window: map on `KoanBrowserViewController::session_data()`, Koan-UI windows only.
Keys `koan.<feature>` (CHECKed). Every `Set…()` writes `AddTabExtraData` / `AddWindowExtraData` immediately (see #670).
Restore hooks, registered in `koan_session_data.cc`:

| Table | Key | Hook | Owner |
|---|---|---|---|
| `kTabRestoreHooks` | `koan.pinned_tab` | `OnRestoringPinnedTab` | [pinned-essentials](pinned-essentials.md) |
| `kTabRestoreHooks` | `koan.container` | `containers::OnRestoringContainerTab` | [space-profiles](../upstream/space-containers.md) |
| `kWindowRestoreHooks` | `koan.folders` | `OnRestoringFolders` | [folders](folders.md) |
| `kWindowRestoreHooks` | `koan.workspaces.shown` | `OnRestoringShownSpace` | [spaces](spaces.md) |

`OnRestoringWindow` merges into an already open window (crash restore into the launch window). Test switch
`kTestWindowData` writes `koan.test` (e2e). Auto-close keys: `koan.last_seen`, `koan.opened_unseen`.

**Hook patches owned:**

| Patch | Hooks |
|---|---|
| `chrome/browser/sessions/session_service_base.cc` | `BuildCommandsForTab` / `BuildCommandsForBrowser` re-append Koan data (rebuild drops extra data) |
| `chrome/browser/sessions/session_restore.cc` | `OnRestoringWindow` in `CreateRestoredBrowser` and open-window path; `ScopedTabStripBatch` in `RestoreTabsToBrowser`. Shares file with Spaces (`SavesTabGroups`) and window sync (`WillRestoreWindow`) |
| `chrome/browser/ui/browser_tabrestore.cc` | `OnRestoringTab` in `CreateRestoredTab` before `NavigationController::Restore` (+ container `site_instance`) |
| `chrome/browser/ui/browser_live_tab_context.cc` | `GetExtraDataForTab` / `GetExtraDataForWindow` / `Create` for ⌘⇧T-reopened tabs and windows |
| `chrome/browser/ui/startup/infobar_utils.cc` | `koan::RestoreAfterCrash()` replaces the crash bubble |
| `chrome/browser/prefs/session_startup_pref.cc` | `kRestoreLastSessionByDefault` |
| `chrome/browser/performance_manager/policies/background_tab_loading_policy.cc` | `min_tabs_to_load_ = max_tabs_to_load_ = 0` behind `kKoanRestoreTabsOnDemand` |
| `chrome/browser/app_controller_mac.mm` | `koan::ReopenLastSession()` in `applicationShouldHandleReopen:` (file shared with Dock menu, external links) |
| `chrome/browser/ui/views/tabs/common/tab_collection_animating_layout_manager.cc` | `DefersTabStripLayout`, `AnimatesTabStripRemoval` |
| `chrome/browser/ui/tabs/tab_strip_model.cc` | `ScopedTabStripBatch` in `CloseTabs` (file mostly Spaces / tab menu) |
| `components/performance_manager/freezing/freezing_policy.{h,cc}`, `public/freezing/cannot_freeze_reason.h`, `freezing/cannot_freeze_reason.cc` | Pinned and played-audio (1 h) freezing exemptions; logic in the patch (component can't depend on `//koan`) |

REBASE.md rows: "Koan tab and window data in the session", "Reopened window keeps Koan's window data", "Reopened tab keeps
its pinned state", "Chromium's first run and startup prompts" (crash restore contract), "macOS Dock click brings the last
window back (Z6)", "Bulk tab changes lay the tab strip out once (#674)", "Restore tabs on demand", "Freezing exemptions",
"Unload Space (no patch)", auto-close paragraph (no patch, symbol list).

**Koan classes.**
- `RestoreAfterCrash` (`koan_crash_restore.cc`): prefs `koan.session.resumed_crashes`, `koan.session.last_resumed_time`
  (`CommitPendingWrite` so kill -9 keeps them), `kStableAfter` 60 s compared at next launch (no timer: App Nap). Posts
  `SessionRestore::RestoreSessionAfterCrash` holding `ExitTypeService::CrashedLock`. Gate `kRestoreAfterCrashWithoutAsking`
  (`koan_branding.h`). Launch-Space merge: `KoanWorkspaceController::MergeStartupSpaceAfterRestore()` (#554).
- `ReopenLastSession` (`koan_session_reopen.cc`): checks startup pref first (`RestoreIfNecessary` moves the session before it
  checks; a move without restore loses the window), then `SessionService::RestoreIfNecessary`. Guard Mac steps
  `scripts/mac/steps/dock_reopen.md` (DR1-DR3).
- `KoanSessionTitles` (owned by `KoanBrowserViewController`): `TitleReporter` calls `NotifyEntryChanged` on `TitleWasSet` for
  the committed entry, so unloaded rows have titles (#613).
- `koan_tab_unload.h`: `IsTabUnloaded`, `IsTabInUse` (`CanDiscard(URGENT, ignore_recent_visibility)`, filters reasons that
  don't count for a user unload; no PM data = in use), `UnloadTab` (`DiscardTab(EXTERNAL)`). Callers: `koan_workspaces.cc`,
  `koan_shortcuts.cc`, `koan_tab_auto_closer.cc` (not the pinned / folder unload: `KoanPinnedTabs::UnloadTabs`).
- `ScopedTabStripBatch` (`kMinTabs` 16): defers the outermost animating layout to batch end, no fade. `ScopedTabStripLayoutNow`
  for code needing current layout (`ForgetRows()`). Koan users: Clear (`koan_shortcuts.cc`), Delete / Unload Space
  (`koan_workspaces.cc`).
- Auto-close: pure rule `auto_close::WhyKept`, `LastUsed`, closed-tab list (`koan_tab_auto_close.*`); per-window
  `KoanTabAutoCloser` (5 min timer, 30 s first check, skips while `SessionRestore::IsRestoring` or a drag, closes with
  `CLOSE_NONE`). Prefs `koan.tabs.auto_close_after_hours`, `koan.tabs.auto_close_notice_time`, `koan.tabs.auto_closed`.
  Same file also hosts Library history deletion (`DeleteProfileHistory`, #474/#582) and Space-profile history forgetting
  (`ForgetSpaceProfileHistory`, `ResumeForgettingSpaceProfiles`, #477): coupling to [library](library.md) and
  [space-profiles](../upstream/space-containers.md).
- Defaults in `koan_prefs.cc`: `kMemorySaverModeState` = enabled; `koan_feature_overrides.cc`: `kInfiniteTabsFreezing` on,
  `kDiscardFrozenBrowsingInstancesWithGrowingPMF` and `kMemoryMeasurementInFreezingPolicy` off, `kSessionRestoreInfobar` off.

**Tests.** koan_browsertests: `koan_session_data_browsertest.cc`, `koan_session_restore_browsertest.cc` (PRE_ restarts:
Spaces, pinned tabs, session data, no extra Space), `koan_crash_restore_browsertest.cc`
(`CrashSelectsTheLaunchUrl` excluded in `scripts/ci/linux_run_tests.sh`, #719), `koan_tab_auto_close_browsertest.cc`.
koan_unittests: `koan_tab_auto_close_unittest.cc`. e2e: `scripts/e2e/many_tabs.mjs` (1000 tabs, time limits),
`restored_tab_titles.mjs`. Guard: behaviour-guards row for #613.

## Decisions

- 2026-10-19: restore the last session by default (`kRestoreLastSessionByDefault`), as Zen. Commit f50ddc0.
- 2026-10-20: restore on demand, Memory Saver on, infinite-tabs freezing on (never pinned / audio tabs). https://github.com/koan-browser/koan/pull/47
- 2026-10-22: Koan features persist through Chromium's per-tab / per-window session extra data, one key per feature, with restore hook tables, not their own files. https://github.com/koan-browser/koan/pull/59
- 2026-11-02: user unload = Chromium discard, gated by Memory Saver's eligibility minus recency/scheme reasons. https://github.com/koan-browser/koan/pull/57
- 2026-11-10: crash restores silently; second crash within 60 s of a silent restore shows the bubble; count compared at launch, not timed. https://github.com/koan-browser/koan/pull/169
- 2026-11-10: macOS Dock reopen goes through Chromium's `SessionService::RestoreIfNecessary`, only when startup pref restores. https://github.com/koan-browser/koan/pull/205
- 2026-11-27: auto-close keeps its own 500-entry / 120-day list instead of raising `kMaxEntries` (⌘⇧T stays the user's undo); off by default; no per-Space opt-out in v1; one timer per window. https://github.com/koan-browser/koan/pull/509
- 2026-11-28: a never-shown background tab counts from when it opened, across restarts (`koan.opened_unseen`). https://github.com/koan-browser/koan/issues/577, https://github.com/koan-browser/koan/pull/593
- 2026-11-28: crash restore brings each Space back once; launch Space's tabs merge into the shown Space. https://github.com/koan-browser/koan/issues/554, https://github.com/koan-browser/koan/pull/566
- 2026-11-29: title changes are written to the session so unloaded rows show titles. https://github.com/koan-browser/koan/issues/613, https://github.com/koan-browser/koan/pull/627
- 2026-11-30: bulk tab changes batch tab strip layout (>= 16 tabs); remaining upstream per-tab cost backlogged (riskier patches, gain only at thousands of tabs). https://github.com/koan-browser/koan/pull/683
- 2026-11-30: session file growth (#670) and damaged-file loss (#676) moved to backlog; draft fixes closed unmerged. https://github.com/koan-browser/koan/pull/671, https://github.com/koan-browser/koan/pull/682

## Open questions

- Damaged session file silently loses every tab; no fallback to older `Session_*`; kill -9 at 2000 tabs reopens wrong Space (backlog). https://github.com/koan-browser/koan/issues/676
- Partly restored session drops Spaces only `koan.workspaces.list` still has; next save makes it permanent. https://github.com/koan-browser/koan/issues/681
- Clear with thousands of tabs grows session file to ~719 MB (5000 tabs), next start 9.5 s / 5.5 GB; cause unconfirmed (Koan's per-change `AddTabExtraData` writes are a candidate). https://github.com/koan-browser/koan/issues/670
- 1000+ tabs: Koan's quadratic work fixed (#683); upstream per-tab teardown, session updates and full strip relayout remain (2000 tabs: Clear 28 s, quit 47 s, restore 17 s). https://github.com/koan-browser/koan/issues/674
- `KoanCrashRestoreHttpUrlBrowserTest.CrashSelectsTheLaunchUrl` times out in linux-build, excluded from CI. https://github.com/koan-browser/koan/issues/719
- Auto-close issue still open after #509 shipped; only the per-Space "Keep this Space's tabs" opt-out remains. https://github.com/koan-browser/koan/issues/482
- Ctrl+Tab walk activates every tab passed, which also refreshes their auto-close "last used" (owner: [shortcuts](shortcuts.md)). https://github.com/koan-browser/koan/issues/539
- Linux Flatpak: Settings > Relaunch quits Koan and doesn't start it (session not resumed until manual start). https://github.com/koan-browser/koan/issues/694
- Unverified: reopened closed windows (⌘⇧T) load background tabs on demand via the same policy patch (USAGE.md claims it).
- Auto-close not done: history cleared while no window is open isn't seen by the list; notice in a minimised window can go unseen.
