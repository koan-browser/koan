# Window chrome

> Status: partly on the new base: frameless shell window, fullscreen, Incognito chip, tab-modal placement yes (Linux); traffic lights, glass, swipes, haptics no, old build only · Platforms: macOS, Linux · Updated: 2026-12-10
> Code: `src/browser/ui/views/koan_traffic_lights*`, `koan_lights_geometry.*`, `koan_window_{controls,corners,corners_geometry,edges,drag,glass,glass_mac}.*`, `koan_zen_window_drag.h`, `koan_native_window_move_mac.mm`, `koan_glass_{state,tint}.*`, `koan_haptics*`, `koan_swipe_{input,tracker,edge_actions}.*`, `koan_scroll_{capture,direction}*`, `src/browser/ui/cocoa/koan_swipe.h`; patches listed under Tech
> Related: [compact-mode](compact-mode.md), [sidebar-tabs](sidebar-tabs.md), [themes-look](themes-look.md), [spaces](spaces.md), [library](library.md), [quick-window](quick-window.md), [settings](settings.md), [glass design](../design/zen-glass.md), [glass audit](../upstream/themes-glass-ntp.md) §2, [macOS fullscreen audit](../upstream/tab-groups-omnibox-fullscreen.md) §3, [Linux fullscreen audit](../upstream/linux-fullscreen.md), [Zen overrides](../upstream/zen-firefox-overrides.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

**New shell, 2026-12-06 (fullscreen, Incognito, dialogs):**

- **Browser fullscreen (F11)**: the page card fills the screen edge to edge, the sidebar leaves and peeks from the
  left edge as in compact mode (same hot zone and slide), and the window buttons hide (`app.css`,
  `fullscreen-mode="browser"`; `app.ts` `sidebarAway_()`). Agent decision, owner to review: F11 hides the sidebar
  like Chrome hides its toolbar and Zen its sidebar, rather than only the buttons. The "press and hold Esc" bubble is
  upstream's `ExclusiveAccessBubbleViews`; its widget exists while fullscreen and is gone right after leaving it
  (read through AT-SPI), so the earlier "still painted" screenshot was a stale capture.
- **Incognito marker**: in an Incognito window the profile button is a labelled chip (Chrome's Incognito icon and
  "Incognito"), in the footer where the profile button sits, like Chrome's Incognito avatar button. Colours are
  Chrome's Incognito theme already (`--color-*`), so the window is dark even in light mode. Core: load-time
  `koanIncognito` (`koan_shell_events.cc`). Agent decision, owner to review: chip in the footer, no extra tint.
- **Profile button** (and the Incognito chip): opens the app menu's "Your Koan" submenu (customize, close, the
  other profiles, add, Guest, manage) as a native menu on the button: `koan::ShowProfileMenu()`
  (`koan_profile_menu.cc`) from `WebUIBrowserPageHandler::OpenProfileMenu()` (patch; REBASE "Profile button opens
  the app menu's profile submenu"). Chromium's profile bubble opened below the footer button, off screen, did not
  close on Esc, and crashed in any window whose profile had another profile beside it: `ProfileMenuView` reads
  `ColorProviderBrowserHelper`, which `BrowserWindowFeatures` makes only for a `BrowserView` (#831). Agent
  decision, owner to review: the same submenu as the app menu rather than a shell list, so there is no new
  shell API and #827's small menu ("Profiles…") lands on it unchanged. A title row on top names the window's
  profile (label and avatar of the app menu's "Your Koan" row, no new string; added by Koan's
  `MenuModelAdapter` subclass). Anchor `kBubbleTopRight`: above the button, towards the page, below only when
  the screen has no room above (X11, Mac). On Wayland the compositor places menus from Chromium's
  `xdg_positioner` request, which upstream makes "below the anchor, flip Y" for every top-level menu
  (`MenuController::SetAnchorParametersForItem`), so it opened below the button, outside the window, unless the
  window was near the screen's bottom. Owner decision (12-10): a `menu_controller.cc` hook asks "above the
  anchor, flip Y" for the `kBubbleTop*` anchors only (no Linux menu but Koan's uses them), so Wayland matches
  X11 and the Mac (REBASE "Menus anchored above open above on Wayland"). Commands
  run from a posted task and the models are freed after the menu closes (a command can close the window).
  `WebUIBrowserWindow::IsOnCurrentWorkspace()` returns `true` (matching `BrowserView` on Linux and macOS) so
  `ProfileBrowserCollection::FindTabbedBrowser()` finds and focuses an existing profile window instead of
  opening a duplicate (REBASE "Switching profiles reuses an existing Webium window").
- **Tab-modal dialogs** (print preview, auth and permission prompts) hang from the page card's top edge, centred on
  the card: `koan::TabModalDialogPosition()` (`koan_modal_dialogs.cc`) from
  `WebUIBrowserModalDialogHost::GetDialogPosition()` (patch; REBASE "Tab-modal dialogs over the page card").
  Upstream lifted them 10 px above the contents, which put print preview's top at the window's edge.
- **Bubbles anchored in the sidebar footer** (an extension's popup, the extensions menu and its dialogs) open above
  the button and towards the page (#845, 2026-12-10). Upstream gives them a fixed `TOP_RIGHT` arrow (below the anchor,
  right-aligned), and on Linux never moves a bubble that doesn't fit (`PlatformStyle::kAdjustBubbleIfOffscreen` is
  false there), so each opened below the window, or below the screen in a maximized one. A hook in `ui/views` (REBASE
  "Bubbles anchored in the shell flip to fit its window") makes every bubble anchored to a WebUI element mirror to the
  side that overflows its anchor's window least, on every platform; the native menus (app menu, extension context
  menu) already did. It is not clamped to the window: in a window shorter than the bubble it reaches past the window's
  edge on the side with more room, and it covers its button only when it doesn't fit between the button and the
  screen's edge either (upstream's screen clamp). A bubble anchored at the top (site info) still opens below. The
  Profile button is left to #853 (a native menu); Chromium's Profile bubble would flip the same way but keeps its own
  height cap from the room below (`ProfileMenuViewBase::GetMaxHeight()`).

**macOS traffic lights in the new shell (#840, 2026-12-10)**: AppKit draws them at the window's top left (Webium's
titled window), and the sidebar's header pads by upstream's `GetTabStripInsetWidth()` (76 px on macOS 26, 82 before)
for them. Compact mode hides them with the sidebar and the peeking sidebar brings them back in its header, as Zen
and Arc do: the shell sends `koanSetWindowButtonsHidden` [hidden] (`app.ts` `updated()`: inset, compact, no peek),
the core sets `standardWindowButton:` hidden (`koan_window_buttons_mac.mm`, Koan code, no patch) and never while
the window is fullscreen, where they are AppKit's title strip's. The peeking sidebar loses its top padding on the
Mac (`:host([compact][traffic-lights])`), so its header sits in the lights' row as it does in place. The pointer on
the lights does not leave the shell: they are in the window's frame view, outside its content view, and Chromium
hit-tests only the content view for the page's mouse events (159 `render_widget_host_view_cocoa.mm`
`-shouldIgnoreMouseEvent:`; drag regions go through `-mouseDownCanMoveWindow`, not hit-testing), so the peek has no
special case for that corner and leaving the window from it hides the sidebar as anywhere else. In fullscreen the
header keeps no room: the core sends the window's own fullscreen in `koan-window-state` {maximized, fullscreen}, the
green button's too, which upstream never tells the page. The core declares both with the load-time boolean
`koanWindowButtons`; the shell sends the message only when it is set, so a new shell loaded into an older core
(`--koan-shell-source`) never sends it (an unknown message is fatal in every Koan build). The core applies the
request to the window it observes (from `koanShellReady`, retried every 100 ms for 5 s while the shell's contents
has no window yet, so a window that opens compact hides them as soon as it exists), again on every bounds, show
state and activation change, and never asks a contents being torn down for its window. The lights appear and
vanish at once while the sidebar slides (a fade is a possible follow-up). Mac check:
`scripts/mac/window_buttons/window_buttons.mjs` reads them from the accessibility tree.
Agent decision, owner to review: hide with the sidebar rather than keep the page clear of the buttons, which would
cost the page a 40 px strip, or a notch in its corner, in a mode that exists to give the page the window. Checked:
Linux CDP run of `scripts/e2e/window_buttons.mjs` (nothing sent, no padding) and the same run with the inset forced
to 76 (what the Mac shell sends and how it lays out); not checked on a Mac.

Verified (Linux, CDP, AT-SPI): F11 full bleed, no window buttons, edge peek; leaving fullscreen restores everything;
Incognito chip in dark and light; print preview's position logged at the card's top (card at 252,8, dialog 764 wide
centred there; before: 10 px higher, clipped at the window edge). Not verified: the Incognito chip's click opening
Chrome's Incognito menu (bubbles don't show in AT-SPI or CDP screenshots), print preview seen on screen after the fix
(no desktop screenshot tool here without cua-driver), macOS.

Everything that makes the OS window feel like Zen's: window buttons that live in the sidebar instead of a title bar,
rounded corners, a translucent (blurred desktop) window on macOS, dragging the window from the top of a page,
trackpad haptics, the touchpad swipe engine, and fullscreen that keeps Koan's layout. Koan has no title bar, so each
job a title bar did (buttons, drag, resize edge, fullscreen strip) needs an owner here.

## Product

- No title bar, ever, in a normal browser window. Popups, apps and horizontal-tab windows keep Chromium's frame.
- Window buttons belong to the sidebar, as in Zen. macOS: AppKit's traffic lights, always visible in the sidebar's
  top row; hidden only when compact mode hides the sidebar; with tabs on the right they stay hidden at rest and reveal
  in a 34 px top-left bar on top-edge hover. Zen's mono controls: three dots in the toolbox text colour until the
  pointer is over them or a sheet is
  open. Linux: the frame's own caption buttons (desktop button layout honoured), hidden until the pointer reaches the
  top edge; on the sidebar's side they stay in its top row.
- Linux: all four corners of a restored window rounded alike (Zen rounds only the top: Koan is deliberately better);
  square when maximized, tiled or fullscreen. The top edge always resizes, toolbar hidden or not.
- Translucent window (macOS 26+): sidebar, toolbar and gutter show the desktop blurred, page is an opaque card,
  Zen's default tint (dark black 40%, light none). Off with Reduce Transparency, while the window is captured, in
  fullscreen. Inactive window goes flat and opaque. Every window, from creation; Battery Saver does not turn it off
  (Zen's doesn't). Detail: [glass design](../design/zen-glass.md). Space theme paint over it: [themes-look](themes-look.md).
- Window drag from the page: empty space in the top 5% of the page moves the window like a title bar. Links, text,
  controls, media, frames keep working; a click stays a click. 4 px threshold, 50 px to un-snap a maximized/tiled window.
- Haptics (macOS): light trackpad tick as a dragged tab's drop slot changes (not the first move), a Space button passes
  another while reordered, the theme picker's sliders pass a step.
- Two-finger swipes: page swipe goes back/forward even with "Swipe between pages" off (Zen overrides the system
  setting). Swipe-between-Spaces numbers and edge actions are Zen 1.24b's; the gestures themselves are
  [spaces](spaces.md) and [library](library.md).
- Fullscreen keeps Koan's layout (both platforms). A page's own fullscreen (video) hides everything; leaving it
  restores the layout, compact mode included.

## Flow

| Surface | macOS | Linux |
|---|---|---|
| Window buttons | Traffic lights in sidebar top row (44 pt row); mono dots until hovered | Caption buttons revealed at the top edge (single toolbar), page slides down; in top row when on sidebar's side |
| Fullscreen | Native fullscreen; top edge brings menu bar + AppKit's ~32 pt title strip with the lights; no toolbar reveal in single toolbar; multiple toolbars keep the toolbar | F11; sidebar, gutter, corners stay; compact mode: edge to edge, screen edge reveals; no window buttons in fullscreen |
| Window drag | Top 5% of page; AppKit native drag (edge tiling, drag to another Space) | Top 5% of page; window manager move |
| Translucent window | Settings > Look and Feel > Theme Settings > Window material > "Translucent window" (only shown on macOS 26+) | n/a |
| Title bar | n/a | Settings > Look and Feel > Theme Settings > Title bar: "Koan's own" / "The desktop's title bar and borders" (only where server-side decorations exist) |
| Window dragging | "Allow dragging the window from web pages" (same pane) | same |
| Haptics | "Haptic feedback on the trackpad" (same pane) | n/a |

- Compact-mode reveal of buttons/toolbar at the top edge, the pointer on the lights holding a revealed toolbar or
  peeked sidebar, and the 2 px fullscreen screen-edge reveals: behaviour owned by [compact-mode](compact-mode.md).
- Pressing empty sidebar space moves the window (`zen.view.draggable-sidebar`): [sidebar-tabs](sidebar-tabs.md).
- Agent/CLI surface: none.

## Tech

Upstream base: Chromium's frame views (`BrowserFrameViewMac`, `OpaqueBrowserFrameView`, `BrowserFrameViewLinux`),
`BrowserNativeWidgetMac`, `GlassFrameService` + `kGlassFrame` (enabled on macOS in `src/browser/koan_feature_overrides.cc`),
immersive fullscreen on macOS, `BrowserWindowFullscreenController` on Linux. Hook rows and re-check assumptions:
`docs/REBASE.md` "After every rebase" table.

Hook patches (all under `patches/`):

| Patch | Hooks |
|---|---|
| `chrome/browser/ui/views/frame/browser_native_widget_mac.mm` | `GetWindowFrameTitlebarHeight` -> `koan::GetTrafficLightsTitlebarHeight`; glass: `CreateGlassBackgroundView` (NSVisualEffectView, HUD material) and `GetGlassTint` in `UpdateGlassEligibility` / `UpdateBackgroundGeometry` / `UpdateBackgroundColor`; also the menu table (`HidesMenuCommand`) |
| `ui/base/ui_base_features.cc` | `kGlassExpandOnHoverEnabled` default false |
| `chrome/browser/ui/views/frame/glass_frame_service.cc` | no `kMaxGlassWindows` cap, no Battery Saver rule, `IsWindowGlassAllowed()` (Reduce Transparency), track window at creation |
| `chrome/browser/ui/views/frame/layout/browser_view_tabbed_layout_impl.cc` (shared) | glass backgrounds (`OnGlassLayout`, `KeepsTopContainerClear`, `SidebarGlassOpacity`), Linux `RoundContentsToWindowCorners`, Mac top-row branch |
| `chrome/browser/ui/views/frame/browser_frame_view_linux.cc` (+ `frame/BUILD.gn`) | `GetRestoredClipRegion`, `GetWindowRoundedCorners` -> `koan::RestoredWindowCorners` (#492) |
| `chrome/browser/ui/views/frame/browser_view.cc` (shared) | `NonClientHitTest` top inset -> `ClientAreaTopForHitTest` (#574); `OnImmersiveFullscreenEntered` / `IsBookmarkBarVisible` -> `KeepsTopContainerInFullscreen`; `GetWidgetForAnchoring` / `FullscreenStateChanged` -> `HidesFullscreenTopChrome` |
| `chrome/browser/ui/views/frame/browser_frame_view_mac.mm` | `UpdateFullscreenTopUI` uses `TOOLBAR_NONE` in Koan's layout |
| `chrome/browser/ui/browser_ui_prefs.cc` | `kShowFullscreenToolbar` registered false |
| `chrome/browser/ui/browser_command_controller.cc` | `IsReservedCommandOrKey` ORs `KeepsReservedCommandsInFullscreen` (macOS branch) |
| `chrome/browser/ui/fullscreen/browser_window_fullscreen_controller.cc` (+ `fullscreen/BUILD.gn`) | `ShouldHideUIForFullscreen` -> `KeepsLayoutInFullscreen` (Linux F11, #518) |
| `chrome/browser/renderer_host/chrome_render_widget_host_view_mac_history_swiper.mm` (+ `renderer_host/BUILD.gn`) | `koan::PageSwipeFollowsSystemSetting()` (false) |

Fullscreen predicates (`KeepsLayoutInFullscreen`, `HidesFullscreenTopChrome`, `KeepsTopContainerInFullscreen`,
`IsContentFullscreen`) live in `koan_compact_mode.h` / `koan_compact_mode_controller.cc`: [compact-mode](compact-mode.md)
owns that code, this note owns the window-level contract.

Koan classes:
- `KoanTrafficLightsController` (owned by `KoanCompactModeController`): re-lays AppKit's title bar when the centring
  height changes, `ClearTitlebar`, mono dots (`SetMonoTrafficLights`, not in fullscreen: #609 ghost), `ShowFullscreenTitlebar`.
  `koan_traffic_lights_mac.mm` hides lights via `standardWindowButton:`. Pure maths: `koan_lights_geometry.h`
  (`MoveClearOf`, `MonoTrafficLightColor`, `GetMonoLightsState`). Row height `kMacSidebarTopRowHeight` = 44 (`koan_sidebar_metrics.h`).
- `koan_window_controls.h`: `GetCaptionButtonAreaSize` (Linux CSD buttons). Linux button hiding after frame
  regeneration: `KoanCompactModeController::CaptionButtonsObserver` (#556).
- `koan_window_corners*.h`: Linux corner radii. `koan_window_edges.h`: Zen's crossed-edge / outside-window tolerance
  maths, used by `KoanOutsideWindowTracker` (compact mode).
- `KoanWindowDragController` (owned by `KoanBrowserViewController`): `RenderWidgetHost::AddMouseEventCallback` on the
  active tab; empty-space check in an isolated world (`IsEmptySpaceScript`, `koan_zen_window_drag.h`); macOS
  `StartNativeWindowMove` (`performWindowDragWithEvent:`, never `RunMoveLoop`: release CHECKs), Linux
  `StartWindowManagerMove`. Feature `kKoanWindowDrag` (on), pref `koan.view.drag_window_from_content`.
- Glass: `koan_window_glass.*` (`StartWindowGlass` from `koan_browser_view_hooks.cc`, Reduce Transparency observer),
  `koan_glass_state.*` (`IsWindowGlassEnabled`, `AddWindowGlassObserver`, `MakeTranslucentLayer`; test switch
  `--koan-test-window-glass`), `koan_glass_tint.*` (`ResolveGlassTint`, `ToolbarIsClear`, `SidebarBackingOpacity`).
  Pref is Chromium's local-state `glass_frame.enabled` (`prefs::kGlassFrameEnabled`).
- `koan::PlayHapticFeedback()` (`NSHapticFeedbackPatternAlignment`; no-op off macOS), local-state pref
  `koan.haptic_feedback`. Callers: `koan_tab_drag.cc`, `koan_sidebar_tabs.cc`, `koan_space_bar.cc`,
  `koan_workspaces.cc`, `koan_theme_picker.cc`.
- Swipe engine: `KoanSwipeTracker` (Gecko SwipeTracker + Zen thresholds, 550 pt on macOS), `koan_swipe_input.h`
  (`MacSwipePhase`, `LinuxSwipePhase`, `LinuxSwipePixelSize`, `TouchpadWheels`), `koan_swipe_edge_actions.h`,
  `KoanScrollCapture` (macOS NSEvent local monitor, #453), `ScrollFollowsFingers`. Consumer: `KoanSpaceSwipe`
  (`koan_space_swipe.*`, [spaces](spaces.md)).
- Settings rows: `src/browser/ui/webui/koan_settings_rows.cc` groups `window-material`, `window-frame` (Linux),
  `window-drag`, `haptics`.

Tests:
- Unit (`koan_unittests`): `koan_lights_geometry_unittest`, `koan_window_corners_unittest`, `koan_window_edges_unittest`,
  `koan_glass_tint_unittest`, `koan_swipe_{input,tracker,edge_actions}_unittest`; window-drag script in `koan_zen_logic_unittest`.
- Browser (`koan_browsertests`, Linux): `KoanCaptionButtonsBrowserTest`, `KoanTopEdgeHitTestBrowserTest`,
  `KoanFullscreenBrowserTest`, `KoanSpaceSwipeBrowserTest`. Caption buttons, top edge and
  `PageFullscreenInsideWindowFullscreenHidesAll` are excluded in `scripts/ci/linux_run_tests.sh` (headless Ozone has no frame, #717).
- e2e: `scripts/e2e/window_drag.mjs`, `fullscreen_{single,multiple,compact}.mjs`, `lights_fullscreen.mjs`,
  `lights_hover_steady.mjs`, `theme_glass.mjs`. Mac steps: `scripts/mac/steps/{glass,glass_urlbar,window_drag,top_edge_lights,fullscreen_edge}.md`;
  video flow `scripts/mac/video/flows/uf_swipe.mjs`.

## Decisions

- 2026-10-19: hidden toolbar uses the frame's own caption buttons, revealed at the top edge, not a permanent strip or Koan-drawn buttons. https://github.com/koan-browser/koan/pull/32
- 2026-11-02: window drag from the page watches the page's mouse events and asks the page in an isolated world, not a hit test. https://github.com/koan-browser/koan/issues/44 https://github.com/koan-browser/koan/pull/66
- 2026-11-04: macOS traffic lights centred in the sidebar's top row via the title bar height hook; AppKit draws them. https://github.com/koan-browser/koan/pull/91
- 2026-11-04: macOS native fullscreen keeps Koan's layout; Chromium's fullscreen toolbar style is none; "Always Show Toolbar in Full Screen" hidden. https://github.com/koan-browser/koan/pull/128
- 2026-11-05: macOS window drag is AppKit's native drag (`performWindowDragWithEvent:`), not `Widget::RunMoveLoop` (release CHECKs). https://github.com/koan-browser/koan/pull/162
- 2026-11-06: in compact mode the traffic lights hide with the sidebar. https://github.com/koan-browser/koan/issues/133 https://github.com/koan-browser/koan/pull/144
- 2026-11-10: glass for every window from creation, NSVisualEffectView HUD material over Chromium's glass frame, no Battery Saver rule. https://github.com/koan-browser/koan/pull/103
- 2026-11-10: top edge in a compact window shows nothing; in fullscreen AppKit's title strip with the lights slides in, as Zen. https://github.com/koan-browser/koan/issues/178 https://github.com/koan-browser/koan/pull/182
- 2026-11-10: Zen's mono traffic lights on by default, no setting. https://github.com/koan-browser/koan/pull/226
- 2026-11-10: haptics setting added (Zen has only the pref). https://github.com/koan-browser/koan/issues/80 https://github.com/koan-browser/koan/pull/238
- 2026-11-10: page swipe ignores "Swipe between pages" (Zen Z29). https://github.com/koan-browser/koan/pull/246
- 2026-11-11: mono dots view only stops drawing under the pointer, never hides (hiding ended its own hover: flicker). https://github.com/koan-browser/koan/pull/279
- 2026-11-12: multiple toolbars keep the top toolbar in macOS fullscreen. https://github.com/koan-browser/koan/pull/311
- 2026-11-26: swipe scroll events captured app-wide on macOS while a swipe owns the gesture. https://github.com/koan-browser/koan/issues/453 https://github.com/koan-browser/koan/pull/467
- 2026-11-27: Linux F11 keeps Koan's layout (hook in `ShouldHideUIForFullscreen`, not the frame's). https://github.com/koan-browser/koan/issues/518 https://github.com/koan-browser/koan/pull/531
- 2026-11-27: Linux caption buttons re-hidden after the frame is regenerated on theme change. https://github.com/koan-browser/koan/issues/556 https://github.com/koan-browser/koan/pull/565
- 2026-11-28: Linux top edge resizes with the toolbar slid away (hit-test top clamped). https://github.com/koan-browser/koan/issues/574 https://github.com/koan-browser/koan/pull/575
- 2026-11-29: Linux restored windows round all four corners (better than Zen). https://github.com/koan-browser/koan/issues/492 https://github.com/koan-browser/koan/pull/563
- 2026-11-30: Linux touchpad drives the sidebar swipe; taken scrolls' synthetic wheel events dropped by time stamp. https://github.com/koan-browser/koan/issues/495 https://github.com/koan-browser/koan/pull/529
- 2026-11-30: no mono dots in fullscreen (AppKit moves the title bar; dots left a ghost). https://github.com/koan-browser/koan/issues/609 https://github.com/koan-browser/koan/pull/641

## Open questions

- Window-frame browser tests need a real frame in CI (X11 under Xvfb). https://github.com/koan-browser/koan/issues/717
- Dragging the page behind the open floating URL bar moves the window: intended? https://github.com/koan-browser/koan/issues/428
- Light Space theme on a dark Mac: glass keeps the dark appearance, low sidebar contrast. https://github.com/koan-browser/koan/issues/291
- Not tracked by an issue: camera notch strip in macOS fullscreen (Zen's black, Koan's AppKit's); no window buttons in Linux F11 (Zen shows a strip); glass, mono lights and haptics still unverified on a Mac (ZEN_PARITY).
