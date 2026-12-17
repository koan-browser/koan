# Compact mode and layouts

> Status: partly on the new base: compact mode (upstream vertical-tab collapse, Ctrl+S, edge peek) yes; layouts, toolbar hiding, content card controller no, old build only · Platforms: macOS, Linux · Updated: 2026-12-17
> Code: `src/browser/ui/views/koan_compact_mode_controller.*`, `koan_compact_mode.h`, `koan_content_card.*`,
> `koan_content_radius.h`, `koan_outside_window_tracker.*`; prefs in `src/browser/koan_prefs.{h,cc}`
> Related: [sidebar-tabs](sidebar-tabs.md), [window-chrome](window-chrome.md), [url-bar](url-bar.md),
> [shortcuts](shortcuts.md), [settings](settings.md), [quick-window](quick-window.md), [glance](glance.md),
> [split-view](split-view.md), [upstream: macOS fullscreen](../upstream/tab-groups-omnibox-fullscreen.md) §3,
> [upstream: Linux fullscreen](../upstream/linux-fullscreen.md), [upstream: Z15 toolbar UI](../upstream/toolbar-chromium-ui.md),
> [Zen behaviour: compact mode](../research/zen/behaviour/compact-mode.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

Zen's window layout in Chromium: the page as a floating rounded card, two layouts (single toolbar, the default, and
multiple toolbars), and compact mode, which hides the sidebar and/or toolbar until the pointer reaches an edge. One
per-window controller owns all three; every state is a profile pref shared by all windows.


## New shell (rethink/v1, 2026-12-06)

- **Toggle motion** (2026-12-06): the sidebar slides out or in on its transform; the page takes its final size at
  once and slides from its old left edge to its new one (`setCompact_()` in `shell/src/app.ts`, Web Animations on
  `#main`, `--koan-dur-slow`), so nothing jumps and the page isn't resized per frame. While it slides back the
  sidebar sits above it (`:host([sliding])`). [Feel pass](../findings/shell-feel-pass-2026-12-06.md).
- **macOS window buttons** (#840, 2026-12-10): the traffic lights hide with the sidebar and come back with the
  peek, in its header; details in [window-chrome](window-chrome.md).
- **Page card border and borderless fullscreen** (2026-12-17): in windowed and docked fullscreen modes, the page card
  keeps a uniform 8 px shell border (`--koan-gutter: 8px`, docked `#main` inline-start padding `0` so `#sidebar`'s 8 px
  padding gives a uniform 8 px gap), concentric 8 px corner radius (`--koan-radius-card: 8px`), and hairline rim +
  ambient shadow (`--koan-card-shadow`). In macOS native fullscreen (`window-fullscreen`, reflected from
  `koan-window-state`) and browser fullscreen (`fullscreen-mode='browser'`), compact mode drops `#main` padding and
  `content-region` border-radius/shadow so a single page fills 100% edge-to-edge while the peeking sidebar floats inset
  over the canvas with zero page jump. Split view (`#contentRegion[split]`) and an open side panel
  (`#sidePanel[mounted]`) keep the rounded card borders. `#hotZone` narrows to `--koan-gutter` (8 px) in
  `window-fullscreen`, fullscreen enter/exit clears hover state and dismisses any active peek, and peek uses a 250 ms
  physical spring-in, 190 ms tuck-out, and 150 ms keep-hover dismiss (`shell/src/motion.css`, `shell/src/app.ts`,
  `shell/src/app.css`).

The Lit shell's compact mode (sidebar hidden, peeks at the left edge) is **upstream's vertical tab strip collapse
state**, not a Koan pref: `tabs::VerticalTabStripStateController` already keeps it per window, writes it into the
window's session data (`vertical_tab_strip_collapsed`) so session restore brings each window back as it was, and
copies the last active window's state into `vertical_tabs.collapsed_state`, which new windows start from. Chrome's
own command `IDC_TOGGLE_VERTICAL_TABS_COLLAPSE` toggles it, on Zen's key Ctrl+S (Cmd+S on macOS; owner's decision
2026-12-06, [shortcuts](shortcuts.md)), from the core's accelerator table (`koan_accelerators.cc`), so the core
handles the key whether the shell or the page has focus. Save Page moves to Zen's Ctrl+Alt+Shift+S; Chrome's
Ctrl+Shift+L is now Zen's inspector key.

- `src/browser/koan_shell_events.cc`: the shell's message handler is the controller's `Delegate` while the shell
  listens (a collapse request applies at once; the shell animates). It sends `koan-sidebar` {collapsed} on ready and
  on every change, takes `koanSetSidebarCollapsed` [bool] from the sidebar button (which flips at once, input never
  waits), and maps the URL bar's `toggle-sidebar` command to the upstream command. The initial state is in the
  shell's load-time data (`koanSidebarCollapsed`), so the first frame is right after a reload or restart.
- The command is enabled only while upstream's tab strip mode is vertical (`CommandActionUpdater` mirrors the
  collapse action, which `UpdateCollapseActionItem()` enables only then), so the handler keeps `vertical_tabs.enabled`
  true; Koan's tabs are always vertical anyway. Chrome's Settings > Appearance no longer shows "Tab strip position"
  or the vertical-tab options under it (owner's decision 2026-12-06; a two-line settings patch, see
  [sidebar-tabs](sidebar-tabs.md)); the mode observer still flips a Top back, for policy or an old profile.
- Verified 2026-12-06 (Linux, Wayland, CDP keys with native key codes): button and Ctrl+Shift+L (now Ctrl+S, checked
  again from shell and page the same day) from shell and page;
  state survives a shell reload and a clean quit (CDP `Browser.close`); Ctrl+N opens with the last state; two
  windows keep their own states across a restart; works in an Incognito window. After a crash (`kill`), the crash
  restore reuses the startup window, so that window takes `vertical_tabs.collapsed_state` (which may be up to ~10 s
  stale, prefs write lazily), not its session value: upstream behaviour, same as Chrome's bubble restore.
- Not done: upstream's "expand on hover" pref (`vertical_tabs.expand_on_hover`) is ignored; the shell always peeks.

## Product

- **Single toolbar** (default, as Zen): no toolbar above the page; the sidebar's top row holds the toggle and
  back / forward / reload, with the URL pill below ([url-bar](url-bar.md)). The page reaches the top, leaving a thin gutter.
- **Multiple toolbars**: Chrome-style toolbar above the page, stripped of Chromium-only UI (Z15).
- **Content card**: the page is inset 8 px from the window (sidebar side: the sidebar's own gap), rounded corners
  that follow the OS window corners as Zen does (macOS 6 px, macOS 26 7 px, Linux 4 px; shadcn look: its xl radius).
  Split view keeps upstream's own cards.
- **Compact mode**: hides the sidebar (single toolbar: only option). Multiple toolbars: hide sidebar, toolbar or both
  (default sidebar, as Zen). Hidden parts slide in over the page at the edge; the page never reflows on reveal.
- Rules: revealed chrome stays while the pointer is on it, while a menu or bubble from it is open, during a tab drag,
  and while the selected tab is the marked empty tab; leaving the window through the edge keeps it out within
  200 pt (sides) / 100 pt (top), as Zen's native tracker.
- **Fullscreen** (macOS native, Linux F11): layout, card and compact mode stay as in a window (Zen does the same).
  Compact mode on + no split view = borderless (page edge to edge, edges of the screen reveal). A page's own
  fullscreen (video) suspends Koan entirely; leaving it restores the prior state.
- Koan differs from Zen: toggle animation slides only the sidebar (page takes final size at once); revealed panel is
  not Zen's inset floating panel (ZEN_PARITY "Different").

## Flow

| Action | macOS | Linux |
|---|---|---|
| Toggle compact mode (also the sidebar toggle button, View > Toggle Sidebar's Width) | ⌘S | Ctrl+S |
| Pin hidden sidebar out until pressed again | ⌘⌥S | Ctrl+Alt+S |
| Switch single / multiple toolbars | ⌃⌥B | Ctrl+Alt+B |

- Sidebar right-click menu: single toolbar shows "Enable compact mode"; multiple toolbars shows a "Compact Mode"
  submenu (Enable, Hide sidebar / Hide toolbar / Hide both), then "Theme…" (Space themes on), "Tabs on the right".
- Settings > Look and Feel: "Browser Layout" picker (Only Sidebar / Sidebar and Top Toolbar); "Show in compact view":
  enable, "What compact mode hides" (Hide Tab bar / Hide Top bar / Hide Both), flash popup (sidebar pops up 800 ms
  on tab switch, off by default, not in split view), background-tab toast (on by default).
- Dragging the sidebar edge closed turns compact mode on and shows "Sidebar hidden! Use … to bring the sidebar back"
  once.
- Top edge: single toolbar shows the window buttons strip (Linux) / nothing (macOS); compact hiding the toolbar slides
  it down. Window buttons and traffic lights: [window-chrome](window-chrome.md).
- Bookmarks bar (when on) docks in Zen's 34 px top bar above the card where the toolbar is hidden.
- Linux F11: no window buttons; Chromium's "press and hold Esc" notice still shows (per USAGE; unverified in code).
- No agent or CLI surface.

## Tech

- **Not an `ImmersiveModeController`** (Linux has only the stub, tied to fullscreen). `KoanCompactModeController`
  (one per window, owned by `KoanBrowserViewController`), `Mode { kNone, kCompact, kSingleToolbar }`, recomputed from
  prefs on layout (`DesiredMode()`, `UpdateActiveSoon()`); `CanCompactMode()` = feature + overlay view + `UseContentCard()`.
- Sidebar hide: upstream expand-on-hover with collapsed width 0; reveal via `ExpandOnHoverLock`s (separate locks for
  hot zone, peek, flash, empty tab, menu, bubble, tab drag, lights). Slide/curve/0.1 s toggle live in
  `koan_sidebar_curve.*` / `koan_sidebar_animation.*` ([sidebar-tabs](sidebar-tabs.md)).
- Toolbar hide: `ParkTopContainer()` moves the top container into the BrowserView's overlay view (mirrors upstream
  `ReparentTopContainerFor{Start,End}OfImmersive`; diff them on rebase), slid by a layer transform (160 ms in,
  200 ms out). Single toolbar parks it permanently; omnibox focus lifts it out as the floating URL bar.
- Edges: `KoanHotZone`s in the card gutter; fullscreen watches a 2 pt screen edge (`CheckFullscreenEdges()`);
  `KoanOutsideWindowTracker` polls `display::Screen` after a leave (all platforms, not in fullscreen).
- Card: `UseContentCard()` / `DrawsContentCard()` (also quick window) / `ContentCardInsets()` /
  `ActiveContentsRadii()`; only the active contents are rounded (rounding the background leaves black corners).
  Radius = `ZenContentCardRadius(ZenOsWindowRadius(), kContentCardMargin=8)`.
- Helpers in `koan_compact_mode.h` called by hooks: `IsCompactModeActive`, `IsToolbarHidden`, `KeepsSidebarNav`,
  `KeepsLayoutInFullscreen` (Linux), `KeepsTopContainerInFullscreen`, `HidesFullscreenTopChrome`,
  `IsContentFullscreen`, `IsCaptionStripCollapsed`, `IsSidebarOnRight` + `MirrorLayoutChildren` /
  `MirrorCornersForSidebar`, `GetDockedBookmarksBarHeight`, `GetRevealedToolbarSidebarInset`, `GetHiddenToolbarRowHeight`.
- Prefs (`koan_prefs.h`): `koan.compact_mode.enabled` (false), `koan.compact_mode.hide` (`sidebar`|`toolbar`|`both`),
  `koan.compact_mode.toolbar_flash_popup` (false), `koan.compact_mode.show_background_tab_toast` (true),
  `koan.compact_mode.drag_collapse_hint_seen`, `koan.single_toolbar` (true), `koan.tabs.on_right`.
  Feature `kKoanCompactMode` (enabled) gates the controller and the settings rows.
- Strings: `koan_zen_compact_strings.h` (Zen's button label / tooltip, MPL).
- Hook patches (rows in `docs/REBASE.md`):
  - `patches/chrome/browser/ui/views/frame/multi_contents_view.cc.patch`: card insets and radii.
  - `patches/chrome/browser/ui/views/frame/layout/browser_view_tabbed_layout_impl.cc.patch`: zero-width strip in
    compact mode, strip top row beside caption buttons with toolbar hidden, revealed-toolbar inset, mirrored corners.
  - `patches/chrome/browser/ui/views/frame/layout/browser_view_layout_impl.cc.patch`: tabs on the right (mirror).
  - `patches/chrome/browser/ui/views/frame/browser_view.cc.patch`: top container kept in macOS fullscreen,
    bookmarks bar in macOS fullscreen, `ClientAreaTopForHitTest` (Linux top-edge resize, #574), fullscreen anchoring.
  - `patches/chrome/browser/ui/views/frame/browser_frame_view_mac.mm.patch`: `TOOLBAR_NONE` in Koan's fullscreen.
  - `patches/chrome/browser/ui/browser_ui_prefs.cc.patch`: `kShowFullscreenToolbar` false on macOS.
  - `patches/chrome/browser/ui/fullscreen/browser_window_fullscreen_controller.cc.patch` (+ `BUILD.gn.patch`):
    `ShouldHideUIForFullscreen()` false where `KeepsLayoutInFullscreen()` (Linux F11).
  - Bubble anchors with the toolbar hidden (`toolbar_view.cc`, `location_bar_view.cc`, `bubble_anchor_util_views.cc`,
    `download_toolbar_ui_controller.cc`, `download_prefs.cc`): anchor logic is [url-bar](url-bar.md)'s
    (`GetBubbleAnchorView()`); compact's part is `ShouldKeepToolbarRevealed()` / `ReconcileBubbleHold()`.
- Tests: `koan_content_radius_unittest.cc`; browser tests `koan_fullscreen_browsertest.cc` (Linux F11, borderless),
  `koan_sidebar_transitions_browsertest.cc` (`CompactMode*`), `koan_caption_buttons_browsertest.cc`,
  `koan_top_edge_hit_test_browsertest.cc`, `koan_quick_window_browsertest.cc`; e2e `scripts/e2e/compact_{close,flash,
  single,variants}.mjs`, `fullscreen_{compact,multiple,single}.mjs`, `layout.mjs`, `tabs_right*.mjs`; Mac steps
  `scripts/mac/steps/compact_*.md`, `fullscreen_edge.md`; Mac video flows `compact_edge.mjs`, `uf_compact.mjs`.

## Decisions

- 2026-12-06: new shell: compact mode is upstream's per-window vertical tab strip collapse state; no Koan pref
  (agent's choice in the button audit follow-up, [findings](../findings/shell-buttons-2026-12-05.md)). Key: Zen's
  Ctrl+S / Cmd+S ([owner](../decisions/2026-12-06-owner-answers-shell-base.md)), replacing the agent's Chrome
  Ctrl+Shift+L.

- 2026-10-19: own controller, not `ImmersiveModeController`; sidebar via expand-on-hover at width 0, toolbar via
  layer transform (ff0b9b8).
- 2026-10-19: card through `MultiContentsView` insets + rounded active contents, same as split view (102f78a).
- 2026-10-19: single toolbar is the default layout, with floating URL bar https://github.com/koan-browser/koan/issues/22
  (https://github.com/koan-browser/koan/pull/23).
- 2026-10-21: compact variants (hide sidebar / toolbar / both) and tabs on the right https://github.com/koan-browser/koan/pull/56.
- 2026-11-04: compact mode like Zen's on Mac: reveal slide, keep-hover, pin, menu holds https://github.com/koan-browser/koan/issues/94
  (https://github.com/koan-browser/koan/pull/98).
- 2026-11-04: single toolbar stays in macOS native fullscreen, no top-edge reveal https://github.com/koan-browser/koan/pull/128.
- 2026-11-05: bubbles point at the URL pill; compact mode holds the toolbar for them https://github.com/koan-browser/koan/pull/163.
- 2026-11-06: collapsed (icon rail) layout dropped; Koan owns the sidebar state https://github.com/koan-browser/koan/issues/154.
- 2026-11-10: card radius follows the OS window radius (Zen's formula) https://github.com/koan-browser/koan/pull/238.
- 2026-11-10: 0.1 s toggle, 200/100 pt outside-window tolerance, borderless fullscreen https://github.com/koan-browser/koan/pull/234.
- 2026-11-10: empty-tab hold keys on the marked empty tab, not any blank page https://github.com/koan-browser/koan/pull/231.
- 2026-11-12: macOS fullscreen keeps the top toolbar with multiple toolbars https://github.com/koan-browser/koan/pull/311.
- 2026-11-27: Linux F11 keeps Koan's layout; page fullscreen hides it https://github.com/koan-browser/koan/issues/518
  (https://github.com/koan-browser/koan/pull/531).
- 2026-11-27: Linux top edge resizes with the toolbar slid away https://github.com/koan-browser/koan/issues/574.
- 2026-11-27: ⌘⌥S pin survives tabs-side and variant changes (Zen drops it only on toggle)
  https://github.com/koan-browser/koan/pull/573, https://github.com/koan-browser/koan/pull/581.

## Open questions

- Pending permission prompt ignores Esc / Block after a resize with compact hiding the toolbar https://github.com/koan-browser/koan/issues/175
- Revealed sidebar is not Zen's inset, rounded, shadowed floating panel (ZEN_PARITY "Different", no issue).
- Several fullscreen / borderless / outside-tracker rows are "unverified on the Mac" in `docs/ZEN_PARITY.md`.
