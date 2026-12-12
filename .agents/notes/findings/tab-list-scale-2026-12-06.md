---
name: tab-list-scale-2026-12-06
description: The sidebar's tab list at 10, 1000 and 5000 tabs before and after making it virtual; what the profile showed, what is still over budget
---

# Tab list at scale, before and after virtualizing (2026-12-06)

`out/Koan` (M159, component, `dcheck_always_on`, so absolute times are inflated against a release build), Linux
Wayland, 16 cores. One window per profile, tabs made by a probe extension as `data:` pages and discarded in batches
(as after a restore). Driven over CDP port 9234; numbers are the shell renderer's main thread (CDP
`Performance.getMetrics` `TaskDuration` over the 750 ms after the action, so it includes every frame the action's
animations cause), `long-animation-frame` entries, and a `requestAnimationFrame` after the update. Medians of 5-8.
Scripts in `.tmp/s4-sidebar/` (not committed). Design: [decision](../decisions/2026-12-06-virtual-tab-list.md).

The window's frame rate was capped near 30 fps throughout (gaps never below ~31 ms, even idle at 10 tabs), so
"to next frame" is at least one 33 ms frame; read the DOM and main-thread columns for the shell's own cost.

| | 10 before | 10 after | 1000 before | 1000 after | 5000 before | 5000 after |
| --- | --- | --- | --- | --- | --- | --- |
| Rows in the DOM / DOM nodes | 12 / 2.5k | 12 / 2.6k | 1002 / 70k | 44 / 5.6k | 5003 / 342k | 38 / 3.5k |
| Switch to a row on screen: DOM updated / next frame | 2.3 / 61 ms | 2.7 / 30 ms | ~48 / ~930 ms (1) | 5.8 / 52 ms | 153 / 3000 ms | 4.6 / 52 ms |
| Same: main thread, all frames | 201 ms | 109 ms | ~1420 ms (1) | 195 ms | 4790 ms | 205 ms |
| Switch to a far row (Ctrl+Tab, URL bar): DOM / frame | | | 48 / 929 ms | 98 / 210 ms | 134 / 2810 ms | 105 / 189 ms |
| New tab (active): main thread / longest frame | 258 / 60 ms | 243 / 68 ms | 662 / 233 ms | 359 / 102 ms | 770 / 1500 ms | 339 / 107 ms |
| Close: main thread / longest frame | 147 / 0 ms | 146 / 0 ms | 761 / 250 ms | 368 / 141 ms | 1179 / 1410 ms | 363 / 149 ms |
| Scroll 100 px a frame: gap median / p95 / max | | | 54 / 238 / 416 ms | 44 / 70 / 127 ms | 249 / 1116 / 2520 ms | 44 / 69 / 104 ms |
| Scroll: main thread per frame | | | 77 ms | 47 ms | 416 ms | 46 ms |
| Idle, 3.75 s | 0.7 ms | 0.6 ms | 1.6 ms | 2.8 ms | 106 ms | 1.6 ms |
| JS heap / shell renderer PSS | 4.3 / 86 MB | 4.2 / 84 MB | 10.8 / 259 MB | 6.4 / 107 MB | 30 / 858 MB | 10.5 / 126 MB |
| Restart, shell exists to active row painted | | | | | 26.8 s | 3.3 s |

(1) Before, every row was on screen in the DOM; the 1000-tab "before" switch rows were spread over the list.

After, every row of the table is flat from 1000 to 5000 tabs; before, they grew with the tab count.

## What the profiles showed, in order

1. **Every row in the DOM** (before): at 5000 tabs a frame cost 1-3 s, most of it style, layout, `PrePaint` and
   `Layerize` over 342k nodes, on every frame any row changed (a switch, a new tab, a hover). Fixed by the virtual
   list.
2. **Building a row was expensive**: ~2 ms per row (dcheck build) in `connectedCallback` / first render, a
   good part of it the close button (`cr-icon-button`, its own shadow root and `cr-icon`) and the back button's
   `cr-icon`. With the list virtual this is paid every time rows scroll into view: scrolling first cost 50 ms a frame
   with gaps of 200 ms. Fixed: native buttons with inline icons, the back button only on rows away from their pinned
   page, and scrolling draws rows in steps of three instead of half a screen at once.
3. **The first virtual list drew everything between two places** on a far switch (it unioned the old and new
   ranges): 2.3 s. Fixed: a jump draws only where it lands.
4. **The selection's colour and shadow transition repainted the shell for 200 ms** after each switch, about 8 main
   frames at 10-17 ms each, mostly `Layerize`. Fixed: the selection chip is a layer that fades by opacity (main
   thread for a near switch 275 -> 195 ms at 1000; 201 -> 109 ms at 10).
5. **A tab's own change (title, icon, loading) rebuilt the whole row list** from the tree. Now it patches its row;
   a switch patches two rows. Adding, closing and moving still rebuild the list from the tree: ~5-10 ms of script at
   5000 tabs (`indexItems_`, `refresh_`, the tree walk), the "new tab script" growth from 1000 to 5000 above.
6. `tab.ts` added its context-menu and middle-click listeners in `connectedCallback`, so a row moved in the list (Lit
   moves it by re-inserting) got another set each time (read from the code, not reproduced). Now added once.

## Still over budget (shell/AGENTS.md)

- **Main thread per interaction** is ~100-200 ms against a 4 ms budget, at any tab count. It is no longer the list:
  each animation frame costs 10-17 ms, mostly `Layerize` (`PaintArtifactCompositor::Update`) over the whole shell,
  plus 9-28 ms forced layouts when rows change. Unverified how much of that is the `dcheck_always_on` build; measure
  a release build before working on it.
- **A far switch** builds ~40 rows (~100 ms DOM, ~190 ms to the frame). Recycling row elements instead of keyed
  rows would cut it but breaks the keyed list the FLIP and tile motion rely on; not done.
- **Restart at 5000 tabs**: the window appears 75 s after launch, before the shell has anything to do (upstream
  builds every restored tab synchronously; at 1201 tabs it was 5 s, [finding](session-restore-2026-12-06.md)).

## Found, not fixed

- Dropping a tab dragged up past a collapsed group's header puts it before the group's hidden tabs, so it lands
  above the header (`commitDrag` anchors on the tab row above, skipping the header). Pre-existing.
- Upstream Wayland: `chrome.windows.update(id, {state: 'normal', focused: true})` on a minimized window crashed the
  browser (`wayland_toplevel_window.cc:359 Check failed: xdg_toplevel_` in `WaylandToplevelWindow::Restore`).
- Quitting with 5000 tabs takes over a minute, and exited through the dangling `raw_ptr` report at exit (fixed
  2026-12-06: [finding](exit-dangling-ptr-2026-12-06.md)).
- Selecting a tab with Enter or Space from the keyboard moves focus to the page (the content region focuses the
  webview on every switch); arrows then no longer move in the list.
