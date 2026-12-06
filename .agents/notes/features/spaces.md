# Spaces

> Status: not on the new base; old build only, see develop history · Platforms: macOS, Linux · Updated: 2026-12-06
> Code: `src/browser/ui/views/koan_workspaces.*`, `koan_workspaces_mac.mm`, `koan_spaces.h`, `koan_space_{bar,header,menu,creation,drag_logic,swipe,add_swipe,navigation}.*`, `koan_move_to_space.cc`, `koan_stored_{space,tab}.*`, `src/browser/koan_space_title.*`, `patches/chrome/browser/ui/tabs/tab_strip_model.cc.patch` (and the rest under Tech)
> Related: [space-profiles](../upstream/space-containers.md), [remote-spaces](../upstream/remote-spaces.md), [window-sync](window-sync.md), [pinned-essentials](pinned-essentials.md), [folders](folders.md), [themes-look](themes-look.md), [session-restore](session-restore.md), [sidebar-tabs](sidebar-tabs.md), [library](library.md), [upstream audit](../upstream/tab-groups-omnibox-fullscreen.md) §1, [agent Space lifetime](../upstream/agent-space-lifetime.md), [Zen behaviour](../research/zen/behaviour/spaces.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

Zen's Spaces (workspaces): named sets of tabs in one window, one shown at a time, switched from the sidebar's
bottom bar, keys, swipes or the wheel. The core of Koan's Zen layout; every other sidebar feature (Essentials,
pinned tabs, folders, themes, profiles) hangs off the active Space.

## Product

Rules that must hold:

- The window always shows exactly one Space. Every unpinned tab belongs to a Space; new tabs open in the active one.
  A new window starts in a Space named "Space".
- A Space whose last tab closes stays, on Zen's hidden empty tab (Zen shows an empty Space; Koan needs a tab, see Tech).
  The last Space can't be deleted. Delete asks first; a deleted Space never comes back (a reopened tab of it lands in
  the Space shown, Zen reopens into its Space if it still exists).
- Switching lands on the tab the Space was left on, also after a restart.
- Tabs in other Spaces keep running (only Koan's 5-MRU background policy freezes); switching never freezes.
- None of Chromium's tab group UI shows in a Spaces window (group header, editor bubble, Group Tab, saved-group
  dialogs); Chrome's group shortcuts do Zen's nearest thing. A Space is never collapsed.
- Spaces survive a start that restores no session (On startup = New Tab page / pages, macOS Dock reopen): names,
  icons, themes, profiles and pinned tabs come back.
- Private windows and New Blank Windows have no Spaces.

Deliberate differences from Zen: empty Space keeps a hidden tab; no tab tear-off out of the window (user's choice);
on Linux no default Space 1-10 keys ([#496](https://github.com/koan-browser/koan/issues/496)).

## Flow

| Action | Surface | macOS | Linux |
|---|---|---|---|
| Create | "+" > Create Space, Space menu, palette, swipe past last Space, ⌘⌃P | ⌃⌥N | Ctrl+Alt+N |
| Next / previous | bottom bar button, header menu list, wheel over sidebar (horizontal, or vertical + modifier), 2-finger swipe | ⌘⌥→ / ⌘⌥← (also ⌘⌃X / ⌘⌃Z) | Ctrl+Alt+Right / Left |
| Space 1-10 | | ⌃1…⌃0 | none by default (#496) |
| Rename / icon | double-click name / icon in header; Change Name…, Change Icon…; F2 with header focused | | |
| Move tabs | tab menu > Move To; drag to sidebar edge (20 px, 500 ms, repeats) or onto a Space button | | |
| Reorder | drag bottom-bar buttons (5 px threshold, haptic tick on Mac); Library > Spaces | | |
| Unload / Delete | Space menu (header right-click, "..." button, or a Space button) | ⌘⌃W asks Delete | |

- **Header**: active Space's icon + name above its tabs, "..." menu on hover, keyboard focusable (Enter/menu key opens
  menu). With an SSH profile it also shows the tunnel dot ([remote-spaces](../upstream/remote-spaces.md)).
- **Space menu**: Change Name… and Theme… (active Space only, as Zen), Change Icon…, Set Profile ▸, Extensions…,
  Connect over SSH…, the Spaces list (from the header only), Unload Space, Unload All Other Spaces, Create Space,
  Delete Space, Space Routing Settings.
- **Bottom bar**: Library button, Space switcher (one narrow button per Space, hidden with one Space, scrolls sideways
  when full), "+" Create menu (Create Space, Create Folder, New Split, New Tab; features register entries).
- **Create-a-Space form**: replaces the Space in the sidebar (expands a compact sidebar over the page): emoji picker,
  name, Profile row, Theme…, Create Space (enabled once named) / Cancel; Enter / Escape.
- **Swipe**: follows the fingers (Zen's tracker numbers); past the first Space opens the Library, past the last shows
  the "+" ring that opens the Create form. Edge actions only via `koan.workspaces.swipe_actions.edge_actions`.
  macOS follows the fingers regardless of natural scrolling; Linux (Wayland, X11) follows the desktop's setting.
- **Settings > Tab Management > Workspaces**: wrap-around, natural scroll, wheel modifier key.
- **macOS menu bar**: Spaces menu (Create Space, Edit Theme…, Change Name…, Change Icon…, Next/Previous Space).
- **Agents**: tasks open in temporary background Spaces that go with their last tab ([agent-control](agent-control.md)).

## Tech

- **Model**: a Space = a non-ephemeral `TabGroup` in a normal, non-OTR window; active Space = the focused group of
  upstream's group focus mode (`features::kTabGroupsFocusing`, forced on in `koan_feature_overrides.cc`; Koan gate
  `kKoanWorkspaces`). `KoanWorkspaceController::IsEnabled()` decides per window.
- **Healing, not prevention**: every tab strip / group change posts `Update()` → `EnsureOneSpaceShown()` (re-adds a
  closed Space under the same id with an empty tab, puts loose tabs back, re-focuses), `NormalizeSpaces()`,
  `DisconnectSavedGroups()`, `CloseGroupEditors()`; DCHECK builds end with `CheckSpaces()` (G14 leak detector).
- **Storage** (`ReadSpace()` / `WriteSpace()` are the only place that knows):
  - group title `"<emoji> <name>"` (`koan_space_title.h` splits by grapheme); group colour is a constant grey
    (`kSpaceGroupColor`), not the theme;
  - theme and profile as per-tab session data on the Space's tabs: `koan.space_theme`, `koan.space_container`;
  - shown Space + tab: window session data `koan.workspaces.shown` (`kShownSpaceSessionKey`);
  - `koan.workspaces.list` (`prefs::kWorkspaceList`): `{id, title, color, theme, container, active, pinned:[StoredTab]}`
    of the last-used window, for `RecreateStoredSpaces()`; ids (`GetStoredSpaceId()`) let folders find their Space
    (`StoredSpaceIndex()`);
  - window sync's `SpaceRecord.id` is the cross-window identity (bookmarks per Space use it).
- **Prefs**: `koan.workspaces.{wrap_around_navigation,natural_scroll,scroll_modifier_key,swipe_actions.edge_actions}`,
  `koan.workspaces.tint`; `tint_applied/_saved_color/_saved_variant` only for `MigrateWorkspaceTint()` (remove after 2027-03).
- **Temporary Spaces**: `CreateTemporaryBackgroundSpace()` for agent tasks; runtime marker, removed on final group
  closure, not on detach (`../upstream/agent-space-lifetime.md`).
- **Swipe**: `KoanSpaceSwipe` over `koan_swipe_tracker.h` / `koan_swipe_input.h` (Linux phases from fling events);
  `KoanSpaceAddSwipeView` for the "+" ring; mouse wheel through upstream's `vertical_tab_strip_focus_swipe_controller.cc` (no patch).
- **Drag**: pure logic and constants in `koan_space_drag_logic.h` (unit-tested); the drag itself is `KoanTabDrag` ([sidebar-tabs](sidebar-tabs.md)).
- Space shortcuts live in `KoanShortcutController` ([shortcuts](shortcuts.md)); group commands go through
  `RunGroupCommand()` from both the ActionItem route and the legacy command route (`koan_command_policy.cc`).

Hook patches (all under `patches/`; REBASE "Shared hooks" rows):

| Patch | Hook |
|---|---|
| `chrome/browser/ui/tabs/tab_strip_model.cc.patch` | `EnterFocusMode` → `koan::PickSpaceTab` (last tab); `RotateFocusedGroup` → `koan::WrapsSpaces`; `ExitFocusMode` toast off (`ShowsFocusExitedToast`); `AddTab` → `PlaceUnindexedTab` (new tabs at Space top); tab menu commands (Move To) |
| `chrome/browser/ui/views/tabs/common/tab_strip_view_layout.cc.patch` | `PlaceSpaceHeader`: header / Create form between pinned and unpinned |
| `chrome/browser/ui/views/tabs/common/tab_group_view_vertical_layout.cc.patch` | `ShowsSpaceHeader` hides upstream group header + Unfocus pill; `SpaceGroupRows` (shared with folders) |
| `chrome/browser/ui/views/tabs/common/tab_view.cc.patch` | `KeepsOtherSpacesRunning` (no focus freezing, G2) |
| `chrome/browser/ui/views/tabs/common/tab_strip_collection_controller.cc.patch` | `ApplySpaceColor` (window colour is the Space theme's, G1) |
| `saved_tab_group_model_listener.cc`, `sessions/session_restore.cc`, `ui/browser_live_tab_context.cc` patches | `SavesTabGroups()` false: Spaces aren't saved groups; `DropKoanDisconnectedListeners()` (G8) |
| `chrome/browser/ui/views/frame/browser_native_widget_mac.mm.patch` | `HidesMenuCommand`: Group Tab hidden (G7, shared table) |
| `chrome/browser/ui/browser_command_controller.cc.patch` | legacy command route into the command policy (G4, shared) |
| `chrome/browser/ui/views/frame/vertical_tab_strip_region_view.cc.patch` | `IsSidebarClientArea`: Create form isn't window caption |
| `chrome/browser/ui/views/tabs/common/tab_group_view.cc.patch` | snap and row hooks for the sidebar rows |

Upstream reused without patch (REBASE guards): `AddToGroupForRestore`, `SetSelection`, `SetTabPinned`, `MoveGroupTo`,
`browser_navigator.cc` focused-group fallback, `DiscardEligibilityPolicy::CanDiscard` (Unload).

Tests: koan_unittests `KoanSpaceTitleTest`, `KoanSpaceDragLogicTest`, `KoanSpaceNavigationTest`, `KoanStoredSpaceTest`,
`KoanStoredTabTest`; koan_browsertests `KoanSpacesBrowserTest` (31, incl. agent Space lifetime),
`KoanSpaceSwipeBrowserTest`; e2e `scripts/e2e/{spaces,workspaces,spaces_switching,spaces_relaunch,space_drag}.mjs`;
Mac steps `scripts/mac/steps/{space_drag,spaces_saved_groups}.md`.

## Decisions

- 2026-10-19: Spaces are upstream tab groups shown through group focus mode, not a new collection or tabs kept out of
  the model ([phase 2 research](../research/phase2-workspaces-essentials.md) option a).
- 2026-11-02: Zen's Spaces UI: header, bottom bar, Create form, emoji picker, Move To, unload ([#34](https://github.com/koan-browser/koan/issues/34), https://github.com/koan-browser/koan/pull/57).
- 2026-11-06: Koan owns focus mode's side effects (colour, freezing, collapse, group commands, saved groups); keep heal-after-the-fact model; stored list for no-restore starts (G1-G14, https://github.com/koan-browser/koan/pull/159).
- 2026-11-10: Theme stored as tab session data, not group colour; group colour constant grey (https://github.com/koan-browser/koan/pull/62).
- 2026-11-10: Drag across Spaces with Zen's edge timing; reorder by dragging buttons ([#76](https://github.com/koan-browser/koan/issues/76), https://github.com/koan-browser/koan/pull/224).
- 2026-11-10: Same Spaces in every window ([#75](https://github.com/koan-browser/koan/issues/75), https://github.com/koan-browser/koan/pull/244); see [window-sync](window-sync.md).
- 2026-11-10: Stored list keeps each Space's pinned tabs, restored unloaded (Z20, https://github.com/koan-browser/koan/pull/245).
- 2026-11-11: No tab tear-off out of the sidebar/window (https://github.com/koan-browser/koan/pull/302).
- 2026-11-11: Zen's swipe edge actions, about:config-style pref only (https://github.com/koan-browser/koan/pull/284).
- 2026-11-11: Clear leaves the Space on its hidden empty tab (https://github.com/koan-browser/koan/pull/304).
- 2026-11-23: Agent Spaces are temporary: removed with their last tab, by explicit marker not name/icon ([#430](https://github.com/koan-browser/koan/issues/430), https://github.com/koan-browser/koan/pull/431).
- 2026-11-23: Two-finger swipe follows the fingers with Zen's numbers (https://github.com/koan-browser/koan/pull/436).
- 2026-11-28: Crash restore brings back each Space once (https://github.com/koan-browser/koan/pull/566).
- 2026-11-30: Linux swipe from touchpad scroll events (Wayland, X11) ([#495](https://github.com/koan-browser/koan/issues/495), https://github.com/koan-browser/koan/pull/529).
- Deferred: `chrome://flags/#tab-groups-focusing` Disabled turns Spaces off (G13; hiding it needs a flags-UI patch).

## Open questions

- Partly restored session loses Spaces only the pref still has: https://github.com/koan-browser/koan/issues/681
- Sidebar work grows with tab count (Create Space, Clear, switch hang at 1000+ tabs): https://github.com/koan-browser/koan/issues/674
- Linux: no keys for Space 1-10 (Zen uses Alt+1…Alt+0): https://github.com/koan-browser/koan/issues/496
- Sync Spaces, pinned tabs, Essentials between Macs without Google: https://github.com/koan-browser/koan/issues/484
- Unverified: swipe and edge actions on real Mac / Linux hardware ("not tested" per `docs/ZEN_PARITY.md`); legacy app menu "Tab groups" placeholder vs hidden action (audit G4 live check).
