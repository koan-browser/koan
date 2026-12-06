# Sidebar and vertical tabs

> Status: built · Platforms: macOS, Linux · Updated: 2026-12-06
> Code: `src/browser/ui/views/koan_sidebar_*`, `koan_tab_*`, `koan_recent_tab_walk*`, `koan_vertical_tabs_policy.*`, `koan_browser_view_controller.*`, `src/browser/koan_vertical_tabs.*`, `src/browser/koan_tab_*`; patches listed under Tech
> Related: [compact-mode](compact-mode.md), [window-chrome](window-chrome.md), [url-bar](url-bar.md), [spaces](spaces.md), [pinned-essentials](pinned-essentials.md), [folders](folders.md), [split-view](split-view.md), [shortcuts](shortcuts.md), [upstream audit](../upstream/vertical-tabs.md), [auto-close design](../upstream/tab-auto-close.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

Koan's sidebar is Zen's: always-vertical tabs in a full-width sidebar with the Essentials, the Space header, the
Space's pinned section, a separator with Clear, + New Tab and the tabs, and Zen's bottom bar. It is upstream's
vertical tab strip with Koan's rows and rules mounted in it, plus Koan's own tab drag. This note also owns the tab
rules around it: tab menu plumbing, Ctrl+Tab recent walk, which tab is selected on close, closing the last tab,
unloading, closing unused tabs, and the per-window hub (`KoanBrowserViewController`) every feature hangs off.


## New shell (rethink/v1, 2026-12-06)

- **Selection is pending, not awaited** (2026-12-06): a click lights the row in its own frame; the core's event
  confirms it, events of the old tab from before the switch are ignored, and after 1 s without a confirm the strip
  goes back to the core's tab (`activateTab()` / `setActiveTab_()` in `shell/src/tab_strip/tab_strip.ts`;
  [feel pass](../findings/shell-feel-pass-2026-12-06.md)).

The tab right-click menu is upstream's `TabMenuModel`, shown by `TabContextMenuAdapterImpl`. With upstream's tab
strip mode kept vertical ([compact-mode](compact-mode.md)), it says "New tab below" / "Close tabs below";
`koan::AdjustTabMenu()` (`src/browser/koan_menus.cc`) removes its "Show tabs horizontally" switch, and
`koan::AdjustAppMenu()` the same switch in the app menu's More tools. "Add tab to reading list" goes too (owner,
2026-12-06: Koan has no reading list surface). Chrome's Settings > Appearance hides "Tab strip position" and the
vertical tab strip's options under it (expand on hover, "everything menu" button), which Koan's shell ignores: a
two-line patch to `appearance_page.html.ts` (`hidden`), as there is no load-time flag for the row.

A blank tab's row reads "New Tab", not "chrome://newtab": Koan has no new tab page, so chrome://newtab is
`about:blank` with no title and `WebContents::GetTitle()` falls back to the address. The shell's tab row
(`tab_strip/tab.ts` `title_()`) shows "New Tab" for chrome://newtab or about:blank while the title is empty or the
address itself; a blank page that sets a title keeps it.

The footer's bookmark button swaps the tab list for the bookmarks panel ([bookmarks](bookmarks.md)).

Pinned tabs are rows above a line at the top of the list; dragging a tab across the line pins or unpins it, and
middle click closes a tab ([pinned-tabs](pinned-tabs.md)).

## Product

- Always vertical, always expanded (163-500 px, default 230, Zen's). No horizontal tabs, no icon rail, no "Expand
  tabs on hover" switch. The sidebar is hidden only by [compact-mode](compact-mode.md). Zen's collapsed-sidebar layout
  isn't offered (ZEN_PARITY "Missing").
- Rows as Zen: favicon kept while loading (no throbber, `koan.theme.hide_tab_throbber`), no hover cards, close button
  on hover. Clear (on sidebar hover) closes the Space's unpinned tabs but the selected one and audible ones, with a
  "Tabs Closed!" toast; ⌘⇧T reopens them.
- Tabs never tear off into a new window (deliberate, user's choice; Zen does tear off). Dragged onto another Koan
  window's sidebar they move there.
- Closing a window's last tab keeps the window on the hidden empty tab (Zen's `closeWindowWithLastTab` false); only a
  close does: moving the last tab away closes the window. ⌘W on the empty tab closes the window. The empty tab has no
  row and is skipped by Ctrl+Tab, ⌘1-9, tab search and `chrome.tabs.query`. Details owned by [spaces](spaces.md).
- Closing the active tab selects its opener while it hasn't been left, else the most recently used tab (Zen's
  `select-recently-used-on-close`, on).
- Ctrl+Tab in recently used order (Chromium's setting, off by default) walks a list frozen at the first press while
  Ctrl is held: the Space's tabs plus its Essentials, loaded tabs only.
- "Close tabs I haven't used for" (Arc auto-archive, Koan addition, Never by default): never Essentials, pinned,
  folder, audible, agent or in-use tabs; closed tabs go to the Library, not ⌘⇧T. Rules: [design](../upstream/tab-auto-close.md).
- Bulk changes (Clear, Space delete, restore, quit) stay usable at thousands of tabs (#674, partly fixed).

## Flow

- Top row: sidebar toggle (⌘S / Ctrl+S, toggles compact mode, tooltip "Toggle Compact Mode"), back / forward /
  reload; on Linux Zen's app menu button first (Chromium's app menu opens from it, leading-aligned). Chromium's tab
  groups / tab search buttons show on Linux; on macOS with single toolbar they are dropped so the traffic lights,
  toggle and nav share one row (see [window-chrome](window-chrome.md)). URL pill below: [url-bar](url-bar.md).
- Right-click empty sidebar or the toggle: Zen's toolbar menu (Compact Mode, Tabs on the right). Tabs on the right
  mirrors the whole sidebar (also Settings > Look and Feel > Vertical Tabs).
- Empty space below the tabs: double- or middle-click opens the URL bar for a new tab; drag moves the window (macOS on
  press, Linux past the drag threshold). Double-click on the edge resets width; click the edge then Left / Right
  resizes 50 px a press; past the narrowest it hides the sidebar (compact mode, "Sidebar hidden!" toast once), as a
  drag below the snap width does.
- Settings > Look and Feel > Vertical Tabs: "Show New Tab Button on Tab List", "Move the new tab button to the top"
  (off: row after the last tab, new tabs at the Space's end). Settings > Tab Management: select recently used on
  close, close on Back with no history, Ctrl+Tab within kind / skip pending, Ctrl+Tab recently used order, Close tabs
  I haven't used for (test switch `--koan-auto-close-tabs-after=<s>`).
- Tab drag: row copy follows the pointer (stack + count for several), drop line, folder / Space-header bar, glide
  into place, Esc cancels; Space buttons and edges switch Space; drop on Essentials grid / promo; split by holding
  over a row or the page edge ([split-view](split-view.md)); haptic tick per new place on macOS.
- Tab context menu: features add items (split view, pinned tabs incl. Unload / Change Label / Change Icon, Spaces
  Move To, folders). No "Show tabs horizontally".
- Sidebar notification card (bottom of the sidebar, slides in, optional auto-hide): used by [updates](updates.md).

## Tech

- Upstream: `VerticalTabStripRegionView`, `TabStripView`, `VerticalTabStripStateControllerImpl`,
  `TabCollectionAnimatingLayoutManager`, `TabDragController`, `TabMenuModel`. Decision: option A of the
  [audit](../upstream/vertical-tabs.md), keep upstream's strip and lock its state machine through one Koan layer
  (`KoanVerticalTabsPolicy`); debug builds `DLOG(FATAL)` on any mode/collapse change Koan didn't ask for. Commands
  reaching the strip are `Owner::kSidebar` rows in `koan_command_policy.cc`.
- Feature `kKoanSidebar` (`koan_features.cc`, on); off gives upstream behaviour. `koan::OwnsSidebar()` is the one
  predicate.
- Hub: `KoanBrowserViewController` (per BrowserView, `ui::ClassProperty`; created/destroyed by
  `koan_browser_view_hooks.h`). Member order is load-bearing: `vertical_tabs_` first, `shortcuts_` / `command_palette_`
  last. Teardown once, at the first of browser-did-close, `OnWidgetDestroying`, `~BrowserView` (#153 crash).
  `KoanVerticalTabsPolicy::IsClosing()` is the one "window going away" answer.
- Classes: `KoanSidebarTabsController` (rows, Clear, toast, empty-space clicks/drag, edge keys, drag haptics;
  implemented in `koan_sidebar_tabs.cc`), `SpaceTabRows` (rows inside the Space group layout), `KoanTabDrag` +
  `KoanTabDragImage` (Koan's drag; upstream's waits on the press and only runs for cross-window drags),
  `RecentTabWalk` (pure, driven by `KoanShortcutController::CycleToRecentTab`), `KoanTabActivationTracker` +
  `koan_tab_hooks` (MRU-on-close), `ScopedTabStripBatch` (>=16 tabs defers strip layouts), `koan_tab_unload`
  (`IsTabUnloaded`, `IsTabInUse`, `UnloadTab`; used by Unload Space, Ctrl+Tab, auto-close), `KoanTabAutoCloser` +
  `koan::auto_close` (pure rule), `koan_tab_menu` (`TabMenuFeature`, ids 3000+100/feature), `koan_sidebar_nav_view`,
  `koan_sidebar_extensions`, `koan_sidebar_header` (top-row layout, client-area hit test), `koan_sidebar_animation` /
  `_curve` / `_corners` (strip slide and corners for compact mode), `koan_sidebar_notification`, `koan_sidebar_metrics`.
- Empty tab: `IsEmptyTab`, `IsHiddenTab`, `EnsureEmptyTab`, `KeepWindowOnLastTabClosed` in `koan_spaces.h`.
- Prefs (`koan_prefs.h`): `koan.tabs.on_right`, `koan.tabs.show_newtab_vertical`, `koan.view.show_newtab_button_top`,
  `koan.theme.hide_tab_throbber`, `koan.tabs.rename_tabs`, `koan.tabs.select_recently_used_on_close`,
  `koan.tabs.close_on_back_with_no_history`, `koan.tabs.ctrl_tab_within_kind`, `koan.tabs.ctrl_tab_skip_pending`,
  `koan.tabs.auto_close_after_hours`, `koan.tabs.auto_close_notice_time`, `koan.tabs.auto_closed`; Chromium's
  `kCtrlTabMru`. `vertical_tabs.*` prefs are reset to defaults (`RemoveOldPrefs()`). Default width
  `kSidebarDefaultWidth` 230. Session keys: `koan::auto_close::kLastSeenSessionKey`, `kOpenedUnseenSessionKey`.
- Hook patches (`patches/chrome/browser/...`; REBASE.md "After every rebase" rows):
  - `ui/tabs/vertical_tab_strip_state_controller_impl.cc`: always vertical, collapse only via policy, nothing saved.
  - `ui/tabs/tab_strip_prefs.cc`: `vertical_tabs.enabled` defaults to `IsSidebarEnabled()`; registers Koan prefs.
  - `ui/views/frame/vertical_tab_strip_region_view.cc`: Zen width limits, snap, drag-to-hide, client area, right side.
  - `ui/views/tabs/vertical/vertical_tab_strip_top_container.cc`: nav buttons in the top row, mirroring.
  - `ui/views/tabs/common/tab_strip_view.cc`, `tab_strip_view_layout.cc`: rows outside a Space, end rows.
  - `ui/views/tabs/common/tab_view.cc`, `tab_group_view.cc`: no hover cards; `tab_view_vertical_layout.cc`: icon gap;
    `vertical_tab_style_views.cc`: Zen row / tile painting.
  - `ui/views/tabs/common/tab_collection_animating_layout_manager.cc`: batch-deferred layout, no fade in a batch.
  - `ui/views/animations/tab_strip_animations.cc`: 0.1 s toggle; `ui/views/frame/layout/browser_view_tabbed_layout_impl.cc`
    (shared with compact-mode): single reflow, reveal width, floating corners.
  - `ui/tabs/tab_menu_model.{h,cc}`, `ui/tabs/tab_strip_model.cc`: tab menu hooks, MRU on close, batch.
  - `ui/views/tabs/dragging/tab_drag_controller.cc`: `KeepsTabDragInWindow` (no tear-off).
  - `ui/tabs/back_to_opener/back_to_opener_controller.cc`, `ui/tabs/saved_tab_groups/saved_tab_group_model_listener.cc`.
  - `ui/browser.cc`: `KeepWindowOnLastTabClosed` in `TabStripEmpty()`; `ui/browser_commands.cc`: Ctrl+Tab / ⌘1-9
    skip hidden tabs (shared with spaces); `extensions/api/tabs/tabs_api.cc`: query skips the empty tab.
  - `ui/views/toolbar/app_menu.cc`, `ui/views/app_menu/action_app_menu.cc`: leading-aligned app menu (Linux).
  - `ui/views/frame/browser_view.cc`: `OnBrowserViewCreated` / `OnBrowserViewDestroying` (hub lifetime).
- Tests: unit `koan_recent_tab_walk_unittest`, `koan_tab_search_unittest`, `koan_sidebar_curve_unittest`,
  `koan_sidebar_corners_unittest`, `koan_tab_auto_close_unittest`. Browser: `koan_sidebar_top_row_browsertest`,
  `koan_sidebar_transitions_browsertest`, `koan_tab_management_browsertest`, `koan_tab_auto_close_browsertest`; last
  tab in `koan_spaces_browsertest` (`CloseTabOnTheLastListedTabKeepsTheWindow`); drag in `koan_essentials_drop_` and
  `koan_split_view_browsertest`. e2e `scripts/e2e/{sidebar_*,vertical_tabs_*,empty_tab,tab_management,many_tabs,tabs_right*}.mjs`;
  Mac `scripts/mac/vtabs.sh` (audit tests, status in [findings](../findings/vertical-tabs-tests.md)).

## Decisions

- 2026-10-19: per-window controller off BrowserView hooks, not upstream subclassing (408f6d5).
- 2026-10-20: Zen tab list in upstream's strip: New Tab row, rows, Clear (https://github.com/koan-browser/koan/pull/50).
- 2026-11-05: Zen's pinned section above separator + New Tab, inside the Space group (https://github.com/koan-browser/koan/pull/150).
- 2026-11-06: Koan owns the strip's state, option A, one policy layer (https://github.com/koan-browser/koan/issues/154, https://github.com/koan-browser/koan/pull/155).
- 2026-11-11: no tab tear-off; drags stay in the window (https://github.com/koan-browser/koan/pull/302).
- 2026-11-11: closing the last tab keeps the window on the empty tab (https://github.com/koan-browser/koan/pull/96); ⌘W next to it keeps the window 2026-11-19 (https://github.com/koan-browser/koan/pull/387).
- 2026-11-11: no hover cards (https://github.com/koan-browser/koan/pull/206); no throbber, MRU Ctrl+Tab skips unloaded tabs (https://github.com/koan-browser/koan/pull/214).
- 2026-11-11: default width 230, no snap to 240 (https://github.com/koan-browser/koan/pull/221); "new tab button to the top" setting (https://github.com/koan-browser/koan/pull/250).
- 2026-11-12: close selects the recently used tab once the closing tab was left (https://github.com/koan-browser/koan/pull/333).
- 2026-11-13: Koan's own sidebar drag; upstream's only for cross-window (https://github.com/koan-browser/koan/issues/372, https://github.com/koan-browser/koan/pull/377).
- 2026-11-20: top-row controls are client area, need hit-test browser test + real-click Mac step (https://github.com/koan-browser/koan/pull/400); no floating corners in compact mode (https://github.com/koan-browser/koan/pull/399).
- 2026-11-28: close unused tabs, Never by default, closed tabs in the Library (https://github.com/koan-browser/koan/pull/509).
- 2026-11-29: Ctrl+Tab walk list frozen while Ctrl is held (https://github.com/koan-browser/koan/pull/508).
- 2026-12-01: batch strip layouts for bulk tab changes; upstream per-tab cost left in backlog (https://github.com/koan-browser/koan/pull/683).

## Open questions

- Ctrl+Tab walk ranks passed-over tabs as recently used; Zen counts only the stop: https://github.com/koan-browser/koan/issues/539
- Sidebar work still grows with tab count (upstream per-tab cost): https://github.com/koan-browser/koan/issues/674
- Clear with thousands of tabs bloats the session file: https://github.com/koan-browser/koan/issues/670
- `KoanSidebarTransitionsBrowserTest.EmptySpaceIsWhereNoRowIsWhateverGetsThePress` fails in linux-build: https://github.com/koan-browser/koan/issues/719
- Auto-close shipped (#509) but its issue is still open: https://github.com/koan-browser/koan/issues/482
- The tab menu's Unload discards through `KoanPinnedTabController::Discard()`, not `koan::UnloadTab`, so it skips the
  `IsTabInUse` check Unload Space applies (unverified whether intended).
