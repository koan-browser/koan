---
name: tab-batch-scale-2026-12-10
description: Sidebar batch tab operations at 1000 and 5000 tabs before and after coalescing row rebuilds per frame (#835); what remains browser-side
---

# Sidebar batch tab operations, before and after per-frame coalescing (2026-12-10)

Unpacked Linux new-base build (commit `65dbe56e7`, M159, `dcheck_always_on`) with `--koan-shell-source` swapping only
the built shell (`shell/out`), `--renderer-process-limit=2`, local HTTP page (`127.0.0.1`), private headless Mutter
Wayland desktop (`1440x900`). Driven over CDP by `scripts/e2e/tab_batch_scale.mjs` with the probe extension
(`scripts/e2e/extensions/tab_batch_probe`) discarding background tabs after creation. Opening a bookmark folder of 200
tabs crashes the base build for another reason ([#829](https://github.com/koan-browser/koan/issues/829)), so multi-tab
arrival is measured via moving 1000 tabs in from another window and reopening a closed group of 50 committed tabs with
the shell already up.

## Root cause

In `shell/src/tab_strip/tab_strip.ts`, `onTabsCreated` looped `addTab` per tab and `onNodesClosed` looped `removeItem`
per node; `addTab`, `removeItem`, `onNodeMoved`, `onCollectionCreated`, `updateTabGroup`, and split updates each called
`refresh_()` synchronously. Each `refresh_()` walked the full tree, re-indexed every row, and updated `items_`, so a
batch of N tab changes rebuilt the whole row list N times (`O(N^2)`). In `shell/src/tab_strip/tab_tree.ts`, `remove()`
and `move()` copied `parent.children` via `.filter()` per tab (`O(N^2)` in a batch). In `shell/src/app.ts`,
`onTabAdded_` and `onTabClosed_` called `refreshLayout()` (two Mojo round trips for back/forward state) on every tab
even for background tabs.

## Fix

- `shell/src/tab_strip/tab_strip.ts`: observer events update `TabTree` immediately and schedule a single row rebuild
  (`scheduleRebuild_`) or row patch (`patched_`) for the next animation frame (`requestAnimationFrame`). Any reader
  before the frame (`willUpdate`, keyboard navigation, `closeTab_`, `itemsForDrag`, `commitDrag`) calls `flushRows_()`
  first so focus, drag state, virtual range, and FLIP animations see the up-to-date tree. `fireSplits_()` still runs
  synchronously at every structural mutation (before `tab-added`/`tab-closed`, O(splits) via `TabTree.splitNodes_`,
  O(1) when empty) so closing a split pane never leaves `contentRegion.splits_` pointing at a dead tab id. While
  `document.hidden`, a single one-shot 100 ms fallback keeps `items_`/`tabCount_` fresh without polling when idle, and
  `visibilitychange` to visible drops stale `leaving_` entries and flushes without replaying animations.
  `disconnectedCallback` cancels any pending frame or timer and removes the visibility listener.
- `shell/src/tab_strip/tab_tree.ts`: `remove()` and `move()` detach nodes in place (`splice`) instead of copying
  `parent.children` per event, and `splitNodes_` tracks split collections incrementally so `splits()` is O(splits).
- `shell/src/app.ts`: `onTabAdded_` and `onTabClosed_` call `refreshLayout()` only when the affected tab is active,
  coalesced via `queueMicrotask` to at most once per task.

## Numbers (1000 tabs before vs after, and 5000 tabs after)

| Scenario | Metric | 1000 before | 1000 after | 5000 after |
| --- | --- | --- | --- | --- |
| Close other tabs | `refresh_()` rebuilds (observer calls) | 1000 (1000) | 2 (1000) | 2 (5000) |
| Close other tabs | Longest shell task (`longtask`) | 761 ms | 54 ms | 112 ms |
| Close other tabs | Shell main thread total (`TaskDuration`) | 1004 ms | 336 ms | 3243 ms |
| Close other tabs | Longest animation frame (incl. browser stall) | 770 ms | 734 ms | 12802 ms |
| Group all but one | `refresh_()` rebuilds (observer calls) | 1001 (1001) | 1 (1001) | |
| Group all but one | Longest shell task / main thread total | 566 / 664 ms | 90 / 365 ms | |
| Close group | `refresh_()` rebuilds (observer calls) | 1001 (1000) | 2 (1000) | |
| Close group | Longest shell task / longest frame / main thread | 427 / 435 / 773 ms | 0 / 116 / 350 ms | |
| Move 1000 tabs from another window | `refresh_()` rebuilds (observer calls) | 1000 (1000) | 28 (1000) | |
| Move 1000 tabs from another window | Shell main thread total | 3481 ms | 589 ms | |
| Reopen closed group (50 committed tabs, shell up) | `refresh_()` rebuilds (observer calls) | 104 (272) | 4 (285) | |
| Reopen closed group (50 committed tabs, shell up) | Longest shell task / main thread total | 119 / 1009 ms | 58 / 584 ms | |

`refresh_()` runs twice on close batches: once for the batch itself, and once when the closing rows finish their fade
out. At 5000 tabs, `before` was not re-run in this pass because building the 5000-tab fixture one-by-one takes ~27
minutes due to the browser-side slowdown below.

## Still over budget (separate browser-side issues)

- **Browser UI thread stalls during large closes and cross-window moves**: on Close other tabs at 5000 tabs, the
  shell's longest JS task is 112 ms (`refreshes: 2`), yet `long-animation-frame` reports a 12.8 s frame gap because
  the browser process blocks BeginMainFrame while synchronously closing 4999 `WebContents` on the UI thread (same for
  moving 1000 tabs across windows: 9.3 s gap with 0 ms shell `longtask`).
- **One-by-one tab creation growth**: opening tabs one by one slows from ~3.4 s per 100 near 0 tabs to ~6.9 s per 100
  near 1000 tabs, and up to ~75.8 s per 100 near 5000 tabs (38 s per 100 around 2300 tabs), almost entirely
  browser-side. Tracked as a separate issue to file.
- **Single-frame shell render cost**: in this `dcheck_always_on` build, a single Lit render and `Layerize` pass is
  50–112 ms against `shell/AGENTS.md`'s 50 ms long-task budget (same pre-existing baseline noted in
  [tab-list-scale-2026-12-06.md](tab-list-scale-2026-12-06.md)).
