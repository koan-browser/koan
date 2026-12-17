# Sidebar and vertical tabs

> Status: new shell (rethink/v1): tab list virtual, keyboard list, active tab kept in view; right sidebar, resizable width, sidebar context menu & tab group menu added
> Platforms: macOS, Linux (new shell verified on Linux only) · Updated: 2026-12-16
> Code: `shell/src/tab_strip/` (`tab_strip.*` list, virtual window, keyboard, FLIP; `tab.*` row; `tab_group.*`;
> `tab_group_menu.*`; `tab_drag_delegate.ts`; `tab_tree.ts`), `shell/src/sidebar_menu.ts`,
> `shell/src/app.{ts,html.ts,css}` (sidebar, right placement, resize, sidebar context menu),
> `shell/src/sidebar_resize.ts`, `src/browser/koan_sidebar_prefs*`, `src/browser/koan_menus.cc` (tab menu)
> Related: [decision: virtual tab list](../decisions/2026-12-06-virtual-tab-list.md),
> [finding: scale before/after](../findings/tab-list-scale-2026-12-06.md), [pinned-tabs](pinned-tabs.md),
> [session-restore](session-restore.md), [compact-mode](compact-mode.md), [url-bar](url-bar.md),
> [upstream audit](../upstream/vertical-tabs.md) (old build)

The sidebar is the window's tab list: tiles and pinned rows on top ([pinned-tabs](pinned-tabs.md)), then tab groups
and tabs, then "+ New Tab". It is the shell's `webui-browser-tab-strip` over Chromium's tab strip API (Webium's
`tab_strip_api`); the core owns the tabs, the strip mirrors them (`TabTree`) and sends commands. People keep
thousands of tabs, so the list has to cost the same at 5000 as at 10.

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
vertical tab strip's options under it (expand on hover, "everything menu" button), which Koan's shell ignores:
`hidden` in `appearance_page.html.ts`, as there is no load-time flag for the row; one of the dead rows
[settings](settings.md) hides.

A blank tab's row reads "New Tab", not "chrome://newtab": Koan has no new tab page, so chrome://newtab is
`about:blank` with no title and `WebContents::GetTitle()` falls back to the address. The shell's tab row
(`tab_strip/tab.ts` `title_()`) shows "New Tab" for chrome://newtab or about:blank while the title is empty or the
address itself; a blank page that sets a title keeps it.

The footer's bookmark button swaps the tab list for the bookmarks panel ([bookmarks](bookmarks.md)).

Pinned tabs are rows above a line at the top of the list; dragging a tab across the line pins or unpins it, and
middle click closes a tab ([pinned-tabs](pinned-tabs.md)).

## Tab drag (new base, #837, 2026-12-10)

Upstream's `TabDragService` runs the drag natively (`components/browser_apis/tab_drag/`); the shell's
`tab_drag_delegate.ts` is its drop target and moves the rows.

- **No tear-off** (the owner's rule since 2026-11-11, PR #302, kept on the new base): a tab dragged out of the
  sidebar stays attached to its window: `kKoanTabsTearOff` in upstream's `tab_drag_session.cc` (Koan's hook,
  [REBASE](../../../docs/REBASE.md) "Tab drags never tear off"). So moving a tab to another window by drag is gone
  too; the tab menu's "Move tab to new window" / "to another window"
  does it. Dragging every tab of a window (one tab) still moves the window, as upstream.
- **Outside the sidebar** (the tab strip's rect plus 15 px, upstream's tear threshold): the rows go back to the
  tree's order and the dragged row to its slot; a drop there is a cancel.
- **Cancel** (Escape, lost capture, a drop outside, the target leaving): the rows are rebuilt from the tab tree
  (`restoreItemsForDrag()` → `refresh_()`), never from a copy taken when the drag began, so a tab closed during the
  drag leaves no ghost row and titles are current.
- Escape reaches the drag through upstream's input adapters (`AuraInputAdapter` pre-target handler,
  `MacInputAdapter` app monitor). The Linux report's "Escape does nothing" was the test bench: on the private
  Mutter, the first key from a fresh RemoteDesktop virtual keyboard loses its key-down, and the pointer's button
  events after it never reach Koan (moves still do), so the drag never saw the release and the next move out of the
  sidebar tore the tab off. Any key sent first avoids it.
- Test: `scripts/e2e/tab_drag_cancel.mjs` (drives the shell's drop target over CDP); real pointer steps in #837's
  pull request.

## The list at scale

- **Virtual** ([decision](../decisions/2026-12-06-virtual-tab-list.md)): the pinned section is always drawn; below it
  only rows within half a screen of the viewport, plus the active, focused and dragged rows, are in the DOM, with a
  spacer per run of rows not drawn. Row heights are fixed per kind (row 32, group header 36, measured from the DOM),
  so a row's place is a prefix sum (`indexItems_`, `rangeAt_`, `drawnRows_`). The strip scrolls itself (`:host`
  overflow), not `.tabstripDiv`. Scrolling redraws in steps of three rows.
- **Work follows the change**: a tab's own update patches its row; a switch patches two rows; adding, closing and
  moving rebuild the row list from the tree (O(n) script, ~5-10 ms at 5000 in the dcheck build). Numbers:
  [finding](../findings/tab-list-scale-2026-12-06.md) (5000 tabs: switch 3 s -> 52 ms to the frame, renderer
  858 -> 126 MB, flat from 1000 to 5000).
- **Batched per frame** ([#835](https://github.com/koan-browser/koan/issues/835)): events update the tree at once;
  the rebuild (and the row patches) wait for the next animation frame (`scheduleRebuild_`, `queueFlush_`), so a
  batch of N tabs costs one rebuild, not N. During a sustained multi-frame structural burst (more than two
  back-to-back rebuilds within 250 ms, e.g. moving 1000 tabs across windows or reopening a large group on a
  non-stalled 60–120 Hz compositor), further rebuilds coalesce onto a 200 ms timer without enter/leave motion.
  Whatever reads the rows first (a render's `willUpdate`, a key, a drag,
  a close, `commitDrag`) calls `flushRows_()`. Split changes still fire synchronously (`fireSplits_()`, O(splits)
  via `TabTree.splitNodes_`, O(1) when empty) before `tab-added`/`tab-closed` so `contentRegion.splits_` never goes
  stale. While `document.hidden`, a one-shot 100 ms fallback keeps `items_`/`tabCount_` fresh without polling while
  idle, and `visibilitychange` flushes without replaying stale leaving/entering animations. The toolbar's
  back/forward state is asked for only when the active tab is added or closed, once per task (`app.ts`). Numbers:
  [finding](../findings/tab-batch-scale-2026-12-10.md); e2e: `scripts/e2e/tab_batch_scale.mjs`.
- **Active tab in view**: whenever it changes (click, Ctrl+Tab, new tab, close, restore) the list scrolls to it,
  gliding within a screen, jumping further (`scrollFor_`).
- **Motion**: rows slide in only when new to the list (`entering`), not when scrolled into view; moves still FLIP
  (only drawn rows take part); the selection chip fades by opacity on the compositor (`#chip` in `tab.css`).
- **Keyboard**: the list is one Tab stop (roving tabindex; `tablist` / `tab`, `aria-posinset` / `aria-setsize`):
  arrows, Home, End move over tabs and group headers; Enter or Space selects (focus then goes to the page, as on a
  click); a header's button folds its group; Delete closes the focused tab and focus moves to the next row. Row
  close / back buttons are out of the Tab order (Ctrl+W, URL bar commands).
- **Rows are cheap to build**: native `<button>`s with inline SVG icons, no `cr-icon-button` / `cr-icon` per row.

## Before the rethink (old build, `develop`)

The old build's sidebar was upstream's Views vertical tab strip with Koan's rows, Zen's layout (Essentials, Space
header, pinned section, Clear, bottom bar), Koan's own tab drag, MRU-on-close, Ctrl+Tab recent walk, closing unused
tabs and a per-window hub (`KoanBrowserViewController`), over ~20 hook patches. Its full note (Product, Flow, Tech,
Decisions) is `git show develop:.agents/notes/features/sidebar-tabs.md`; code under `src/browser/ui/views/koan_sidebar_*`
and `koan_tab_*` on `develop`. What it taught: work grew with the tab count until the sidebar hung at 1000+ tabs
([#674](https://github.com/koan-browser/koan/issues/674)); bulk changes bloated the session
([#670](https://github.com/koan-browser/koan/issues/670)). None of it is ported by default.

- **Right sidebar & resizable width (2026-12-13)**:
  - `koan.sidebar.on_right` (profile pref, exposed via `chrome://settings/appearance` > `Sidebar position` and the URL bar's `Move sidebar to other side` command) moves `#sidebar` to the right (`flex-direction: row-reverse`), mirrors `#sidebarHeader` (`#navButtons` left, `#compactButton` with `webui-browser:sidebar-right` right, Linux caption buttons at top-right), moves compact mode's `#hotZone`, slide, peek, and `#remoteEdge` to the right edge, and on macOS hides top-left traffic lights by default (full-height page card, `6 px` top gutter) while sliding in a `34 px` `#topLightsBar` (`[top-lights]`, `cy = 17`) on top-edge hover over `#topHotZone` (Zen behavior).
  - `koan.sidebar.width` (profile pref, `0` = responsive `clamp(212px, 24vw, 248px)`, persisted in `[212, 480]` px and capped at `max(212px, calc(100vw - 320px))`) lets `#sidebarResizer` resize the sidebar by pointer drag, keyboard arrows (`16px` / `Home` / `End`), and double-click reset (`0`).
- **Sidebar right-click context menu & tab group menu (2026-12-16)**:
  - Right-clicking empty sidebar space opens `#sidebarMenu` (`popover="auto"`, built by pure `buildSidebarMenuItems()` in `shell/src/sidebar_menu.ts`, tested by `shell/tools/test_sidebar_menu.mjs`): New tab, Reopen closed tab (live enabled state via `koanCommandStates`), New window, New incognito window, Hide/Show sidebar, Move sidebar to right/left (when `koanSidebarLayoutCore` is set), Reset sidebar width (when custom width is set), Bookmarks / Back to tabs, History, Downloads, Settings. `#pinnedSection` and `#tabScroll` set `app-region: no-drag` so Linux `WindowEventFilterLinux` does not intercept tab-list right-clicks as `HTCAPTION` while `#sidebarHeader` and `#sidebarFooter` remain draggable.
  - Tab group headers (`webui-browser-tab-group`) open `<koan-tab-group-menu>` (`shell/src/tab_strip/tab_group_menu.*`) on right-click, hover/focus `⋯` (`Edit group`) click, `ContextMenu` / `Shift+F10` keyboard trigger, and automatically on newly created untitled expanded groups (`onCollectionCreated` after initial snapshot). Provides live rename (`TabStripService.update` `['title']`), 9-colour picker (`GROUP_COLORS`, `['color']`), New tab in group (`createTabAt` at `lastAbsIdx + 1`), Collapse/Expand (`['is_collapsed']`), Ungroup (`moveNode` to `{components: []}` using `TabTree.unpinnedTabIds()`), and Close group (`closeNodes([id])`). Both popovers integrate with compact-mode peek via `hasOpenPopover_()` and `koan-popover-closed`.

## Open questions

- Not yet rethought on the new base: Ctrl+Tab recently-used order, which tab is selected on
  close, Clear, empty-space clicks, the notification card ([roadmap](../product/roadmap.md)).
- Main thread per interaction is still ~100-200 ms (shell-wide `Layerize` per frame, dcheck build); a far switch
  builds ~40 rows (~100 ms) ([finding](../findings/tab-list-scale-2026-12-06.md)).
- Dropping a tab below a collapsed group's header puts it above the header (`commitDrag`).
- Owner: Delete closing the focused tab; whether pinned rows (uncapped) should be virtual too.
