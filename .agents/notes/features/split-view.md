# Split view

> Status: built (2 panes; Zen's 3-4 pane grid missing) · Platforms: macOS, Linux · Updated: 2026-12-05
> Code: `src/browser/ui/views/koan_split_*`, `patches/chrome/browser/ui/browser_commands.cc.patch`, `patches/chrome/browser/ui/views/frame/multi_contents_view_mini_toolbar.cc.patch`
> Related: [glance](glance.md), [pinned-essentials](pinned-essentials.md), [sidebar-tabs](sidebar-tabs.md), [url-bar](url-bar.md), [shortcuts](shortcuts.md), [session-restore](session-restore.md), [window-sync](window-sync.md), [upstream audit §1](../upstream/split-glance-library-media.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

Two pages side by side or stacked in one window, Zen's split view rebuilt on Chromium's launched split tabs
(`MultiContentsView`). Koan keeps upstream's model, restore and resize, and replaces its entry points and chrome
with Zen's: one-tab empty split, hover pane header, drag-to-split, Zen's labels and limit toast.

## Product

- A split is one unit of exactly two tabs. Zen allows up to four in a grid; Koan can't (Chromium's limit), so a
  third panel shows Zen's toast "Can't add more panels to the split view!" instead of doing anything.
- A split never takes a tab from another Space. The shortcut pairs with the next visible tab of the active Space
  (not one in a collapsed folder), wrapping to the Space's first.
- A split is pinned or unpinned as a whole: pinning, Essentials and dragging take both tabs; a pinned tab split
  with a normal one pins both (rule owned by [pinned-essentials](pinned-essentials.md)).
- Deliberate differences from Zen:
  - an Essential pairs only with another Essential on the shortcut, and opens no empty split (Zen duplicates it);
  - with nothing to pair, the shortcut opens an empty split (Zen does nothing);
  - a pane dropped on the sidebar goes where the drop line shows (Zen leaves it in place);
  - upstream's "Arrange split view" and "Move tab into split view" tab-menu submenus stay;
  - in a split, upstream's "Open link in left/right view" stays and replaces the other pane's page.

## Flow

| Action | macOS | Linux |
|---|---|---|
| Split side by side (with selected tab, else next tab of the Space) | ⌘⌥V | Ctrl+Alt+V |
| Split stacked | ⌘⌥H | Ctrl+Alt+H |
| "Grid" (Zen key; Koan: side by side) | ⌘⌥G | Ctrl+Alt+G |
| Unsplit ("Close Split View"; palette "Expand current view") | ⌘⌥U | Ctrl+Alt+U |
| New empty split | ⌘⇧* (also ⌘⌥N, Chromium's Mac key) | Ctrl+Shift+* |

- On an already split tab, V/H switch the layout; with another tab selected they show the limit toast.
- **Empty split**: ⌘⇧*, palette "New Split View", Create menu "New Split", "Add Split View..." on the current tab,
  or a tab dropped on its own page's edge. An empty pane opens right (or below) with the URL bar over it; what you
  open fills the pane and is selected; Esc or switching away removes the pane. Not on an Essential, a split tab
  or the empty tab.
- **Pane header**: hover a pane, a small tab hangs from its top edge (fades in after 0.1 s). Unsplit button takes
  that tab out and selects it (Shift keeps selection). Drag the grip: panes dim, thumbnail follows; drop on the
  other pane's middle swaps, on an edge puts it on that side at half (side by side or stacked); drop on the
  sidebar unsplits to the line's place. Esc or tab switch cancels. Hidden in page fullscreen, under Glance, during
  a tab drag. No per-pane toolbar.
- **Drag to split**: hold a dragged tab 0.5 s over another row's middle band, or drag it to the page edge (quarter
  of the width/height, not the outer 10 px): card image + fake pane, drop splits. Not for several tabs, Essentials
  or split tabs (toast). A split's row drags whole.
- **Menus**: tab menu "Add Split View..." / "Join 2 Tabs" ("Join N" greyed past two) / "Split Out Tab"; link menu
  "Split Link to New Tab"; Glance's "Split Glance" button ([glance](glance.md)).
- **Settings**: Tab Management > Browsing > "Allow dragging a tab to the edge of the window to open it in split view" (upstream
  pref; see Open questions, Koan's drag ignores it).
- Splits come back after restart (layout, ratio, the split shown) and with Cmd+Shift+T. Pinned splits sync across
  windows.
- Mac: Hide Others / View Source lose ⌘⌥H / ⌘⌥U in the menu bar (`koan_main_menu_mac.mm`); View Source moves to ⌘U.
- Linux: header grip is client area so it rearranges instead of dragging the window (#612).

## Tech

Upstream base: `TabStripModel` split API (`AddToNewSplit`, `RemoveSplit`, `UpdateSplitLayout`,
`UpdateTabInSplit(kReplace)`, `ReverseTabsInSplit`, `MoveSplitTo`), `SplitTabCollection` in the tab tree,
`MultiContentsView` panes + resize area. Verdicts SV1-SV16 and full upstream inventory:
[upstream audit §1](../upstream/split-glance-library-media.md). Reuse: session/tab restore (Koan stores no split
state), resize/ratio, `CloseTab` on a split, extension `splitViewId`.

Hook patches:

| Patch | Hook |
|---|---|
| `chrome/browser/ui/browser_commands.cc.patch` (shared) | top of `chrome::NewSplitTab` -> `koan::OpenEmptySplit`; upstream's split NTP tab picker never loads (SV1, #288) |
| `chrome/browser/ui/views/frame/multi_contents_view_mini_toolbar.cc.patch` | `UpdateState` -> `koan::HidesSplitMiniToolbar()`: hidden, zero size, no outline notch (SV10) |
| `chrome/browser/ui/views/frame/multi_contents_view.cc.patch` (owned by [themes-look](themes-look.md)) | content card gated `!IsInSplitView()`; split panes keep upstream insets/radii |
| `chrome/browser/renderer_context_menu/render_view_context_menu.cc.patch` (owned by [glance](glance.md)) | `AddZenLinkContextMenuItems`: "Split Link to New Tab" relabel when not split |
| `chrome/browser/resources/settings/appearance_page/appearance_page.html.ts.patch` (owned by [settings](settings.md)) | hides `#splitViewDragAndDrop`; row moved to Koan settings, `koan_settings_rows.cc` (#685) |
| tab menu hooks in `tab_menu_model.cc` / `tab_strip_model.cc` (owned by [sidebar-tabs](sidebar-tabs.md)) | `TabMenuFeatureId::kSplitView` range, command 3001 = Split Out Tab |

Koan code (`src/browser/ui/views/`):

- `koan_split_view.{h,cc}`: `AddZenSplitTabMenuItems`, `SplitOutTab` (3001 -> `RemoveSplit`), `SplitByDrag`,
  `ShowSplitLimitToast`, `OpenEmptySplit` (Space's empty tab via `EnsureEmptyTab`, `url_bar()->OpenForEmptySplit`,
  `FinishEmptySplit` replaces or removes the pane), `HidesSplitMiniToolbar`.
- `koan_split_partner.{h,cc}`: `PickSplitPartner`, pure; used by `KoanShortcutController::Split`
  (`koan_shortcuts.cc`), which builds candidates incl. collapsed folders (#553 fix; audit SV2 done).
- `koan_split_header.{h,cc}`: `KoanSplitHeaderController`, per window, owned by `KoanBrowserViewController`; one
  child widget per pane + rearrange widget; `UnsplitFromHeader`, `RearrangeSplitPanes`; macOS re-shown-window guard
  (#391, #394); `CoversScreenPoint` for Linux hit test (#612).
- `koan_split_rearrange.{h,cc}`: pure geometry (24% edge zones, swap vs edge drop), `:split_rearrange` target.
- Elsewhere: `koan_tab_drag.cc` (`UpdatePageSplit`, `kSplitTab`/`kSplitPage` drops), `koan_pinned_tabs.cc`
  (`MatchSplitPinnedState`, `WithSplit`), `koan_glance_controller.cc` (`OpenInSplit`), `koan_commands.cc` (palette),
  `koan_shortcut_table.cc` (bindings), `koan_window_sync_client.h` (`OnSplitTabChanged`).
- Feature overrides: `kIPHSplitViewHorizontalIndirectAccessFeature` disabled (`src/browser/koan_feature_overrides.cc`).

Tests:

- `koan_views_unittests`: `koan_split_partner_unittest.cc`, `koan_split_rearrange_unittest.cc`.
- `koan_browsertests`: `src/test/browser/koan_split_view_browsertest.cc` (14 tests: empty split, header
  unsplit/rearrange, drop sides, pane to sidebar, shortcut Space rules, pinned split sync, hit test);
  `koan_session_restore_browsertest.cc` `SplitViewComesBackShown`.
- e2e `scripts/e2e/glance_split.mjs`, `split_header.mjs`; Mac steps `scripts/mac/steps/split_drag.md`,
  `split_header.md`. Most ZEN_PARITY rows still "pending the Mac pass".

## Decisions

- 2026-10-21: build on upstream split tabs, Zen's labels, Split Out Tab = `RemoveSplit`, limit toast for a third panel; command id 3001 (https://github.com/koan-browser/koan/issues/37).
- 2026-10-21: grid (⌘⌥G) maps to side by side; 3-4 panes out of scope at Chromium's 2 (https://github.com/koan-browser/koan/issues/37).
- 2026-11-11: a split restores as the shown tab; pinned splits stay synced across windows (https://github.com/koan-browser/koan/pull/290).
- 2026-11-12: redirect `chrome::NewSplitTab` to Zen's one-tab empty split; hide upstream mini toolbar (https://github.com/koan-browser/koan/issues/288).
- 2026-11-12: Glance -> Split on a playing page fixed via `tab_stats_tracker.cc` hook (https://github.com/koan-browser/koan/issues/347).
- 2026-11-13: Zen's pane hover header as child widgets over the page (https://github.com/koan-browser/koan/issues/373).
- 2026-11-13: split by drag on rows and page edge in Koan's own sidebar drag (https://github.com/koan-browser/koan/issues/372).
- 2026-11-13: a split's row drags whole; pane dropped on sidebar unsplits at the drop line, unlike Zen (https://github.com/koan-browser/koan/issues/380).
- 2026-11-28: shortcut partner restricted to the active Space, wraps, skips collapsed folders (https://github.com/koan-browser/koan/issues/553).
- 2026-11-29: header is client area in the window hit test so the grip rearranges on Linux (https://github.com/koan-browser/koan/issues/612).

## Open questions

- Flaky `KoanSplitViewBrowserTest.APaneDroppedOnTheSidebarLeavesTheSplitThere` on linux-build (https://github.com/koan-browser/koan/issues/719).
- Header hit-test test needs a real X11 frame in CI (https://github.com/koan-browser/koan/issues/717).
- Koan's sidebar drag-to-split ignores `prefs::kSplitViewDragAndDropEnabled`, so the settings row only gates upstream's drop target (verified by grep; no issue).
- Glance -> Split from an Essential: upstream gives the new tab the pivot's pinned state, likely making the page an Essential (audit SV3; unverified, no issue).
- Glance -> Split keeps the source selected; Zen selects the glance page (audit SV4; not done, no issue).
- Still upstream, unverified live: link drag to page edge (drop target + nudge, 1 s delay), Cmd+Opt+click into split, split row styling, toolbar split button, IPH `SideBySidePinnable`/`SideBySideTabSwitch` (audit SV6/7/11-14; no issues).
