# The sidebar's tab list is virtual: only rows near the viewport are in the DOM

> Date: 2026-12-06 · Status: agent decision, owner to review · Decided by: agent, on roadmap stage 4 ("Sidebar and
> tabs"), focused on scale and the rows' feel

- **The shell draws only the rows near the viewport.** The pinned section (tiles, their divider, pinned rows, the
  pinned divider) is always drawn; below it, rows within half a screen of the viewport, plus the active, focused and
  dragged rows, are in the DOM, with a spacer for each run of rows that isn't. Row heights are fixed per kind (a tab
  row, a group header), measured from the DOM once, so every row's place comes from a prefix sum and a binary search,
  not from layout. Why: with every row in the DOM, a click at 1201 tabs took 250-550 ms to paint and `Layerize` alone
  took 210-310 ms a frame ([finding](../findings/session-restore-2026-12-06.md)); `content-visibility` didn't help
  (shell/AGENTS.md says why). Measured before and after in the [finding](../findings/tab-list-scale-2026-12-06.md).
- **Koan's own few lines, not an upstream list.** `cr-lazy-list` / `cr-infinite-list` (Chromium's WebUI lists) only
  ever add rows as you scroll and never remove them, so scrolling to the end of 5000 tabs builds 5000 rows; they also
  render into a light-DOM slot, which breaks the one keyed grid that lets a row turn into a tile in place and slide
  (FLIP). `lit-virtualizer` isn't in Chromium's Lit bundle; a new dependency for ~150 lines isn't worth its bytes.
- **The active tab stays in view.** When it changes (a click, Ctrl+Tab, a new tab, closing the active one, a restore),
  the list scrolls to show it: it glides when the row is within a screen, jumps when further (a glide over 4000 rows
  would build all of them). A restored window opens on its active tab.
- **Rows slide in only when they are new to the list** (a new tab, a group opened), not when they scroll into view.
- **Keyboard: the list is one Tab stop** (roving tabindex, ARIA `tablist`/`tab`, `aria-posinset`/`aria-setsize` so a
  screen reader knows the whole count): arrows, Home and End move along tabs and group headers, Enter or Space selects
  a tab (focus then goes to its page, as on a click; a header's own button folds it), Delete closes the focused tab
  and focus moves to the next row. The rows' close and "back to pinned page" buttons left the Tab order (with the
  list virtual, a Tab walk through thousands of close buttons couldn't work anyway); Ctrl+W, the URL bar's commands
  and the mouse cover them.
- **Rows are plain elements.** The close and back buttons are native `<button>`s with inline icons, not
  `cr-icon-button` / `cr-icon` (each an element with its own shadow root, much of a row's cost to build, paid
  every time a row scrolls into view). The selection chip fades by opacity on the compositor instead of a
  background and shadow transition, which repainted the shell every frame of the switch.

Open for the owner: Delete closing the focused tab (a key Koan adds; check other browsers before keeping it);
whether the pinned section, unbounded in principle, should be virtual too (Essentials are capped at 12, pinned rows
aren't).

Consequence / code: `shell/src/tab_strip/tab_strip.{ts,html.ts,css}` (`drawnRows_`, `rangeAt_`, `scrollFor_`,
`indexItems_`, `onTabstripKeydown_`), `tab.{ts,html.ts,css}`, `tab_group.{ts,html.ts}`, `shell/src/app.css`
(`.tabstripDiv` no longer scrolls; the strip does), [sidebar-tabs](../features/sidebar-tabs.md).
