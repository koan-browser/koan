# Split view is Chromium's split tabs drawn by the shell; Glance is deferred

> Date: 2026-12-06 · Status: agent decision, owner to review · Decided by: agent, on roadmap stage 4 ("Split view",
> "Glance")

- **Split view keeps upstream's model.** A split is `TabStripModel`'s split tabs (`AddToNewSplit`, `RemoveSplit`,
  `UpdateSplitLayout`, `UpdateSplitRatio`; a `SplitTabCollection` in the tab tree). Session restore, extensions
  (`splitViewId`), the tab strip API and every window then agree on it for free; Koan stores nothing. Verified: a
  split and its ratio come back after a quit and after a crash. Chromium's Views drawing of it (`MultiContentsView`)
  isn't in the Webium window, so the shell draws it.
- **The shell draws the split from the tab strip API.** Webium's tab tree already carries `SplitTab` nodes with
  layout and ratio; the shell turns them into two webviews in the page card, each a card of its own with a gap, and a
  divider. Surface Embed shows any tab's page, and a shown embed makes its page visible, so both panes are live pages
  (checked: `document.visibilityState` is `visible` in both). A click in the other pane focuses its webview; the
  shell activates that tab, as Chrome's split does.
- **Two panes, side by side or stacked.** Chromium's limit; Zen's 3-4 pane grid stays out (as in the old build).
- **Divider motion stays responsive under load.** While dragged, the divider moves by `transform` in the input's
  frame; the panes (a relayout of both pages, unavoidable) follow once per animation frame. The ratio goes to the
  core when let go, with the arrow keys on the focused divider (5% steps, Home/End) or a double click (back to half).
  Ratio clamped to 10-90%.
- **Motion:** a split forming on the active tab slides the new pane in from its side and fades it in (240 ms,
  starting 100 ms late so the page paints at its new size first; until it does, Surface Embed stretches the page's
  last frame); unsplitting slides the other pane out over the page that now fills the card. A tab switch to or from
  a split is instant, like any tab switch. Reduced motion: none.
- **Sidebar: the pair is two rows in one recessed well**, not Zen's single row with two titles. One row would break
  the virtual list's one-row-per-tab model (keyboard order, scroll-to-active, drag), for little gain; revisit if the
  owner wants Arc's single row.
- **Keys: Zen's.** Ctrl+Alt+V (Cmd+Opt+V) split with the next tab side by side (or with the other selected tab when
  two are selected), Ctrl+Alt+H stacked, Ctrl+Alt+U unsplit; on a split tab V/H switch the layout. With nothing to
  pair, V/H open Chromium's own new split with its tab picker page (`IDC_NEW_SPLIT_TAB`, which keeps Chromium's key:
  Alt+Shift+N on Linux, Cmd+Opt+N on macOS). Zen's Ctrl+Shift+* empty split and Ctrl+Alt+G grid aren't bound. The
  partner keeps its pinned state (a pinned tab pairs with a pinned one), so a split never pins or unpins a tab by
  surprise.
- **Glance is deferred, not built.** M159 has no link preview of any kind (no `LinkPreview`/peek feature; desktop
  link preview was deleted upstream before M158). The old Glance needed a Blink patch (`navigation_policy.cc`),
  renderer switches, a renderer Mojo interface and a `WebContents` that isn't a tab; in Webium the shell can embed
  only tabs (`getGuestIdForTabId`), so Glance also needs a new core API to host a non-tab page, plus its own
  security review (it is a page the shell floats over another). That is more than this stage's time box, and split
  view covers part of the need ("look at a link beside this page"). Revisit after the owner says whether Glance is
  worth its permanent cost; if yes, start from Chromium's "Open link in split view" link menu item and a
  shell-hosted card over a background tab, not from the old Blink patch.

Open for the owner: Glance (build, or drop for good); one sidebar row for a split; Zen's empty split key.

Consequence / code: `src/browser/koan_split_view.{h,cc}`, `src/browser/koan_shell_events.{h,cc}`
(`koanSetSplitRatio`, `split-tabs` / `split-stacked` / `unsplit`), `src/browser/koan_accelerators.cc`,
`shell/src/content_region.{ts,css}`, `shell/src/tab_strip/tab_tree.ts`, `tab_strip.ts`, `tab.css`,
`shell/src/omnibox_commands.ts`; [split-view](../features/split-view.md), [glance](../features/glance.md).
