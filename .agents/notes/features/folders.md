# Folders

> Status: not on the new base; old build only, see develop history (new shell shows Chromium tab groups, [sidebar-tabs](sidebar-tabs.md)) · Platforms: macOS, Linux · Updated: 2026-12-06
> Code: `src/browser/ui/views/koan_folder_controller.*`, `koan_folder_views.*`, `koan_folders.h`, `koan_folder_zen_assets.*`, `src/browser/koan_folder_tree.*`, `patches/chrome/browser/ui/views/tabs/common/tab_group_view_vertical_layout.cc.patch` (shared)
> Related: [spaces](spaces.md), [pinned-essentials](pinned-essentials.md), [sidebar-tabs](sidebar-tabs.md), [window-sync](window-sync.md), [session-restore](session-restore.md), [importer](importer.md), [Zen folders research](../research/zen/behaviour/folders.md), [window-sync audit](../upstream/window-sync.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

Zen's tab folders: named, collapsible, nestable groups of tabs inside a Space's pinned section. Koan has them for Zen
parity; Chromium's tab groups can't nest or be pinned, and Koan's Spaces already are tab groups, so folders are Koan's
own model drawn into upstream's vertical tab strip.

## Product

- A folder belongs to one Space and sits in its pinned section: pinned tabs, then folders, then the separator (Clear,
  "+ New Tab"), then normal tabs. Never among normal tabs, never in the Essentials.
- A folder's tabs are pinned tabs of its Space: they survive Clear, have a pinned URL and the pinned close behaviour. A
  tab moved in gets pinned; an Essential leaves the Essentials keeping its pinned URL (Zen's `removeEssentials(tab, false)`).
  Unpinning a folder tab takes it out of the folder.
- Subfolders nest at most 5 levels (`zen.folders.max-subfolders`). A window holds at most 1000 folders (damage guard).
- A Space a folder empties (Delete, Change Space, Convert to Space) survives with a fresh empty tab, as Zen's.
- A collapsed folder still shows its active tab (icon gets three dots) and shows its tab count (Koan-only; Zen shows none).
- Fixed Zen defaults, no settings rows: max-subfolders 5, search hover delay 500 ms, a tab opened from a folder tab
  doesn't join the folder (`owned-tabs-in-folder` off).
- Deliberate differences from Zen: "Remove from Folder" in the tab menu (Zen has none); a folder's own tabs stay
  before its subfolders, and folders before the Space's loose pinned tabs (Zen mixes them); folders are per window
  (synced across synced windows), Zen's are global.
- Missing vs Zen: icon picker (Change Icon...), Share Folder, Live Folders (RSS/GitHub), New Folder in the sidebar's
  empty-area menu and at the top level of the tab menu, Unload button on a collapsed folder's row.
  Full table: `docs/ZEN_PARITY.md` "Folders".

## Flow

- **Create:** "+" at the sidebar bottom > Create Folder (empty folder, name field open); tab menu > Move to Folder >
  New Folder (takes the selected tabs); command palette "New Folder". Enter commits; empty name becomes "Folder".
- **Add / remove tabs:** tab menu > Move to Folder > a folder / Remove from Folder (stays pinned). Drag: on the row's
  middle lights it and drops in as first tab; top fifth (bottom fifth too while collapsed or under two items) shows the
  line beside the folder. Among pinned tabs above folders: leaves, stays pinned. Among normal tabs: leaves, unpinned.
  Unpin (⌃⇧D / Ctrl+Shift+D) takes it out. Adding to a collapsed folder opens it unless it shows the active tab.
- **Move a folder:** drag its row; it closes for the drag, reopens at the drop unless it holds the active tab. Refused
  into itself, its subfolders, among normal tabs, or past 5 levels. Over a Space button or sidebar edge switches Space;
  dropped there moves it. A closed folder's icon opens while a drop would go into it.
- **Collapse / expand:** click the row (a double click toggles twice; no rename by double click, as Zen). Palette:
  Collapse All Folders / Expand All Folders (active Space, offered only when one would change).
- **Search:** hover a collapsed folder 500 ms; popup filters its tabs by title or host, arrows + Enter or click; rows
  show last-active relative time.
- **Folder menu** (right-click row): Rename Folder (hidden when the sidebar shows icons only), Unload All Tabs (switches
  away from an active folder tab, unloads, collapses), New Subfolder, Change Space > (follows the folder to that Space),
  Convert folder to Space (new Space with the folder's name; subfolders stay folders at its top), Unpack Folder (tabs
  and subfolders up a level, stay pinned), Delete Folder (closes its tabs; ⌘⇧T reopens them as loose tabs).
- **Keyboard moves** (⌃⇧PgUp/PgDn, extension `tabs.move`) never pin or unpin: a folder tab pushed past the pinned
  edge snaps back into its folder (visibly, about 0.4 s later; Zen doesn't move it).
- **Restore:** with the session; also without it (startup = New Tab page or pages), the folders of the last-used
  window come back with tabs unloaded. A folder tab closed alone reopens in its folder if it still exists.
- **Sync:** synced windows share folders (name, nesting, Space, order, membership). Collapse state is per window.
- Needs Spaces and Koan's pinned tabs: no folders in Incognito, New Blank Window, or without the sidebar.
- Agent / CLI surface: none.

## Tech

- **Model:** `koan::KoanFolderController` (per window; `TabStripModelObserver`), owned by `KoanBrowserViewController`
  (`folders()`). `KoanFolder`: id, random session `token`, name, collapsed, parent, Space (`TabGroupId`), own
  `tabs::TabHandle`s. Tabs stay ordinary tabs of their Space group; `ArrangeFolders()` keeps each Space's folder tabs
  together after its loose pinned tabs, run after Koan's own folder changes and from `KoanPinnedTabController`'s
  `Normalize()` for foreign moves (one pass, waits for drags and session restore).
- **Tree repair:** `koan::folder_tree` (`src/browser/koan_folder_tree.*`, pure, iterative): `Repair()` caps at
  `kMaxFolders` 1000, drops unknown/self/other-Space parents, breaks cycles, lifts too-deep subtrees; `Walk` gives
  display order. Every outside input (session data, `koan.folders.list`, window sync) goes through
  `RepairFolders()` (#675 startup crash fix).
- **Enable gate:** `IsEnabled()`: feature `kKoanFolders` (on by default, chrome://flags entry in
  `koan_flag_entries.h`) + pinned tabs feature + normal window + Spaces enabled + Koan owns the sidebar.
- **Hook patch (shared with [sidebar-tabs](sidebar-tabs.md)):** `tab_group_view_vertical_layout.cc.patch`
  (`CalculateProposedLayout`): one `koan::SpaceGroupRows` object (`koan_folders.h`); `Place()` per child adds
  `KoanFolderRowView`s before each folder's tabs, indents 14 px per level, gives collapsed-folder tabs zero height
  (hidden after upstream's 200 ms layout animation); `Finish()` adds empty folders and the separator / New Tab rows.
  Rows are removed through `TabCollectionAnimatingLayoutManager::AnimateAndDestroyChildView`. REBASE rows: "Folder
  rows", "Sidebar tab rows after a Space's pinned tabs". No other patch: drag, close, menus are Koan code or upstream.
- **Views:** `KoanFolderRowView` (`views::Button`; Zen icon from `koan_folder_zen_assets.*`, 0.3 s open animation,
  semibold name, `kColorKoanFolderCount` tab count), `KoanFolderSearch` popup. `koan_folder_zen_assets.*` is MPL-2.0
  (ported Zen icon path, labels, `formatRelativeTime`).
- **Menus:** tab menu "Move to Folder" is a `TabMenuFeature` (`AddFolderTabMenuItems` etc., command range 3300+, see
  `docs/REBASE.md`); "+" Create menu entry via `KoanWorkspaceController::AddCreateMenuEntry()`; palette commands in
  `koan_commands.cc` (`new-folder`, `collapse-all-folders`, `expand-all-folders`).
- **Drag:** Koan's own sidebar drag (`koan_tab_drag.*`, `koan_space_drag_logic.*`, owned by
  [sidebar-tabs](sidebar-tabs.md)); folder entry points `DropInFolder()`, `DropFolder()`, `CanHoldFolder()`.
- **Persistence:** session data key `koan.folders` (`koan_session_data.h`, no session patch): folder tree in the
  window's data, each folder tab's token in its own tab data, so membership follows the tab. `OnRestoringFolders`
  `WindowRestoreHook` restores folders before tabs. No-session restore: profile pref `koan.folders.list`
  (`prefs::kFolderList`, `koan_prefs.h`), written by the window the user is in; Spaces' pinned list
  (`koan.workspaces.list`) skips folder tabs. After a crash the window carries stored folders it didn't restore.
- **Window sync:** `koan_window_sync_client.cc` / `koan_window_sync_items.cc` via `FindFolderByToken`,
  `AddSyncedFolder`, `UpdateSyncedFolder`, `OrderSyncedFolders`, `SetSyncedFolderOf`; sync id = token. Design in
  [window-sync audit](../upstream/window-sync.md).
- **Other consumers:** split shortcut skips tabs in collapsed folders (`koan_shortcuts.cc`); tab auto-close exempts
  folder tabs (`koan_tab_auto_closer.cc`, `in_folder`); compact mode keeps the sidebar out while a folder search popup
  is open (`IsFolderRowView`); Arc/Zen import builds folders (`koan_space_import.*`, 5-level cap).
- **Tests:** `koan_unittests` `KoanFolderTreeTest.*`; `koan_views_unittests` `KoanSpaceDragLogicTest.FolderRowsHaveZensZones`,
  `DropsOnAFolderGoIntoItOrBesideIt`, `AFolderDropsAmongItsNewParentsSubfolders`, `AFolderDroppedOnItsOwnPlaceStaysThere`,
  `AFolderNeverDropsAmongNormalTabsOrInARefusal`; `koan_browsertests` `KoanFolderLimitsBrowserTest.*`,
  `KoanFolderLimitsStartupBrowserTest.StartsNormally`, `KoanSpacesBrowserTest.ADroppedFolderTakesItsTabsAlong`,
  `ADroppedFolderNestsAtMostFive`, `ADraggedFolderClosesForTheDragOnly`, session restore
  `FolderTabsAreStoredOnlyWithTheirFolder`, split `SplitShortcutSkipsATabInACollapsedFolder`; e2e
  `scripts/e2e/folders.mjs` (CI only syntax-checks it); Mac steps `scripts/mac/steps/folders.md`, `folder_drag.md`.

## Decisions

- 2026-11-10: folders are Koan's own per-window model drawn by upstream's tab strip via one layout hook, not nested
  tab groups; tabs pinned to the Space; persisted through session data, no session patch. https://github.com/koan-browser/koan/pull/60 (https://github.com/koan-browser/koan/issues/42)
- 2026-11-10: no folder icon picker, Share Folder or Live Folders in v1. https://github.com/koan-browser/koan/pull/60
- 2026-11-11: folders sync across synced windows by token; collapse state stays per window, as Zen. https://github.com/koan-browser/koan/pull/261, https://github.com/koan-browser/koan/issues/262
- 2026-11-12: Arc and Zen import bring folders (5-level cap, deeper tabs go to the deepest folder). https://github.com/koan-browser/koan/pull/371
- 2026-11-13: drops decided by Koan's own drag with Zen's 20% row zones; folders drag by their row. https://github.com/koan-browser/koan/issues/372, https://github.com/koan-browser/koan/issues/380
- 2026-11-30: every folder tree from outside the UI is repaired iteratively and capped at 1000 folders. https://github.com/koan-browser/koan/issues/675, https://github.com/koan-browser/koan/pull/679

## Open questions

- No open folder-specific issues (checked 2026-12-05).
- Sidebar work at 1000+ tabs, folders must keep behaving: https://github.com/koan-browser/koan/issues/674
- Cross-Mac sync of Spaces would carry folders: https://github.com/koan-browser/koan/issues/484
- Folder drag still "pending the Mac pass" per `docs/ZEN_PARITY.md` (unverified whether done).
