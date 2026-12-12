# Owner's answers: menu leftovers, pinned close, bookmarks key, work order (2026-12-06)

> Date: 2026-12-06 · Status: accepted · Decided by: owner

- **Hide both leftovers:** Chrome Settings' "Tab strip position" goes (small settings patch), and "Add tab to reading
  list" leaves the tab menu. Koan has no top tabs and no reading list surface.
- **Pinned close loads in the background:** closing a pinned tab that left its page loads the pinned page in the
  background, so the row is right at once and a restart restores the pinned page
  ([pinned model](2026-12-06-pinned-tabs-model.md)).
- **Bookmarks panel key: Ctrl+Shift+B** (Cmd+Shift+B on Mac), unless Zen's shortcuts have a better fit
  ([bookmarks](../features/bookmarks.md)).
- **Order after shortcuts and pinned tiles:**
  1. Daily-driver fixes: zoom indicator, print preview position, F11 hides the window buttons, incognito marker, URL
     bar empty after a shell reload, URL bar dropdown latency ([#740](https://github.com/koan-browser/koan/issues/740)).
  2. Widevine and an installable Linux alpha (Flatpak) of the new base.
  3. Agents, CLI first, built on OpenCode Browse's own resources (its CLI and skill) as far as possible. An agent must
     get a screenshot of its tab without bringing the tab or the window to the foreground.
  4. Mac build of the clean base, started by the agent once the rest is done, even if the owner is away.

Done 2026-12-06: "Tab strip position" hidden (with the vertical-tab options under it) and "Add tab to reading list"
removed ([sidebar-tabs](../features/sidebar-tabs.md)); Ctrl+Shift+B / Cmd+Shift+B opens the bookmarks panel
([bookmarks](../features/bookmarks.md)).
