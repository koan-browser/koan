# Split view

> Status: built on the new base (rethink/v1), Linux verified (light theme not checked) · Platforms: macOS, Linux ·
> Updated: 2026-12-14
> Code: `src/browser/koan_split_view.{h,cc}`, `src/browser/koan_shell_events.{h,cc}` (`koanSetSplitRatio`, commands
> `split-tabs` / `split-stacked` / `unsplit`), `src/browser/koan_accelerators.cc`,
> `patches/chrome/browser/ui/webui_browser/webui_browser_window.cc.patch` (`OnActiveTabChanged`),
> `shell/src/content_region.{ts,css}`, `shell/src/tab_strip/{tab_tree.ts,tab_strip.ts,tab.css}`,
> `shell/src/omnibox_commands.ts`
> Related: [decision](../decisions/2026-12-06-split-view-upstream-glance-deferred.md) (agent decision, owner to
> review), [glance](glance.md), [sidebar-tabs](sidebar-tabs.md), [shortcuts](shortcuts.md),
> [session-restore](session-restore.md), [upstream audit §1](../upstream/split-glance-library-media.md)

Two pages in one window, side by side or stacked, for comparing, reading beside writing, or keeping a reference in
view. It is Chromium's split tabs, drawn by the shell: Koan adds keys and the drawing, not a model.

## Product

- A split is exactly two tabs (Chromium's limit). Either can be the active tab; the other stays visible and live.
- The page card holds two cards with a gap; the active pane has a thin accent ring. A divider in the gap resizes
  them (10-90%); double click puts it back at half.
- Clicking into a pane makes its tab the active one: the URL bar, back/forward and the sidebar follow it.
- The sidebar shows the pair as two rows in one recessed well.
- Closing either tab ends the split; the other fills the card.
- Splits come back after a restart or a crash, with their ratio and layout (Chromium's session restore).

## Flow

| Action | macOS | Linux |
|---|---|---|
| Split the active tab with the next one (or the other selected tab), side by side; on a split tab: side by side | `⇧⌘\` (Aside) | Ctrl+Alt+V |
| Same, stacked | ⇧⌘- (Aside) | Ctrl+Alt+H |
| Unsplit | ⌃⇧- (Arc) | Ctrl+Alt+U |
| New split with a tab you pick (Chromium's picker page) | ⌘⌥N (Chromium's) | Alt+Shift+N (Chromium's) |
| Resize | drag the divider; focus it (click) and use arrows, Home, End | same |

- The URL bar lists the four commands ("Split view with next tab", "Split view, stacked", "Unsplit", "Split view
  with a tab you pick").
- The partner is the next unsplit tab after the active one, wrapping, with the same pinned state; with none, V/H open
  Chromium's picker split instead.
- The picker ("Choose a tab") is only ever half of a split. Split from a pinned tab it is pinned too (a split is pinned
  or not as a whole) but it is not a pin: it is never in the pinned list, never comes back on its own after a restart
  and never shows in other windows; split from a pinned tile, it is drawn beside its tile above the tiles divider. Out
  of a split (unsplit, its partner closed, a lone one restored) or with nothing left to pick, it closes its tab;
  upstream turned it into a new tab page (#830). That follows Chrome's last-tab rule: when the picker is the window's
  only tab (its partner was closed in a two-tab window, or the picker URL was opened alone), the window closes. When
  every other tab is already in a split, nothing is left to pick, so the split key opens and closes the picker within a
  frame with no visible change.
- Motion: a split forming on the active tab slides its new pane in from its side; unsplitting slides the other pane
  out; switching tabs into or out of a split is instant. Reduced motion: none.

## Tech

- Model: `TabStripModel::AddToNewSplit` / `RemoveSplit` / `UpdateSplitLayout` / `UpdateSplitRatio`
  (`koan_split_view.cc`). Chromium has no command ids for these, so Koan's keys use its own ids (61100-61102,
  `koan_split_view.h`), routed by `koan::RunShellAccelerator` to the window's shell events handler. No patch.
- Shell: the tab strip API's tree carries `SplitTab` nodes (layout, ratio); `TabTree.splits()` lists them and
  `tab_strip.ts` fires `splits-changed` when they change (it used to throw on a split's data change).
  `content_region.ts` shows the active tab's split: both webviews get `.pane`, positioned from `--split`; a divider
  element is added by hand (the region's DOM is manual, Surface Embed proxies break on re-attach). A webview's
  `focus` (a click in its page) fires `koan-pane-focus`; the app activates that tab.
- The picker: Chromium's `chrome://tab-search.top-chrome/split_new_tab_page.html` (`chrome::NewSplitTab`). Its page
  left a split by navigating itself to `chrome://newtab`, which Koan rewrites to about:blank; that navigation from the
  top-chrome WebUI process fails `CanCommitNewOrigin` and crashed the browser on every unsplit (Linux and Mac, #830).
  Patch `chrome/browser/resources/tab_search/split_view/app.ts`: `redirectToNtp_()` calls the page handler's
  `closeWebUiTab()` instead (REBASE row "Split view's tab picker closes itself"). `CloseWebUiTab()` only acts on
  `TYPE_NORMAL` windows, so in an app or popup window it does nothing and the picker stays as an empty list.
  `koan_pinned_tabs.cc` leaves it out of the pinned list (`IsSplitPicker`). Test: `scripts/e2e/split_picker.mjs`.
- Splitting a group's only tab kept the group in the model; the group was lost earlier, by the click on its row: with
  a pinned tab in the window a click reaches the shell's drop (`commitDrag`), which moved the tab with the tab strip
  API's empty path (the ungrouped tabs). Now a drop where the tab already is sends nothing, and a grouped tab's drop
  moves it within its group (the group's path, an index among its tabs) (#830).
- Divider drag: `transform` in the input's frame, `--split` (both pages' layout) once per animation frame, the ratio
  to the core on release (`koanSetSplitRatio` [tab handle, ratio]).
- A hidden tab's webview is full-card size; shown in a pane, its page needs a frame at the new size, and until it
  paints Surface Embed stretches the old one. The slide-in starts 100 ms late to hide it.
- Unfocused pane visibility: upstream `WebUIBrowserWindow::OnActiveTabChanged` assumed one visible tab per window and
  called `old_contents->UpdateWebContentsVisibility(Visibility::HIDDEN)` even when switching panes within a split,
  stopping the unfocused pane's compositor until resized or re-focused (while `SurfaceEmbedWebPlugin` kept skipping
  `SynchronizeVisualProperties` because CSS `visibility` and bounds stayed unchanged). `koan::AreInSameSplit`
  (`koan_split_view.cc`) guards that call in `webui_browser_window.cc` so both split panes stay `VISIBLE`; switching
  away to another tab still hides both panes (`OnActiveTabChanged` + `SurfaceEmbedConnectorImpl::OnVisibilityChanged`).
  Test: `scripts/e2e/split_visibility.mjs`.

## Decisions

- 2026-12-06: upstream's split model drawn by the shell; Zen's keys; two rows in a well, not one; Glance deferred
  ([decision](../decisions/2026-12-06-split-view-upstream-glance-deferred.md), agent decision, owner to review).
- 2026-12-06, owner: Mac split keys are Aside's and Arc's, not Zen's ⌥⌘V/H/U, which took macOS's Hide Others and
  Chrome's View Source ([decision](../decisions/2026-12-06-mac-keys-after-aside.md)).

## Open questions

- Owner: one sidebar row for a split (Arc, Zen) instead of two in a well; Zen's empty split (Ctrl+Shift+*).
- Unverified: light theme (the test profile follows the GTK theme and `browser.theme.color_scheme2` couldn't be set
  from CDP; every colour used is a theme variable or a tint of one, as the page card's); macOS; latency from key to
  split (frames suggest ~150 ms to the first split frame, not measured with a trace); tab drag of a split row;
  Chromium's link menu "Open link in split view" and tab menu split items in Webium; a split with an unloaded or
  discarded tab after restore.
- Divider grip is a hairline pill; no hover header per pane (the old build's Zen header), no drag-to-split.

## Before the rethink

The old build (Views, `develop`) used the same upstream model and replaced Chromium's split chrome with Zen's:
one-tab empty split, hover pane header with unsplit and rearrange, drag-to-split on rows and page edges, a limit
toast, Space rules for the partner. Code: `git show develop:src/browser/ui/views/koan_split_view.cc` and
`koan_split_header.cc`, `koan_split_partner.cc`, `koan_split_rearrange.cc`; the note's old-build version is
`git show dfbd90d2:.agents/notes/features/split-view.md`. Kept: upstream model, Zen's keys, partner rule (minus
Spaces). Not ported: empty split, pane header, drag-to-split, limit toast.
