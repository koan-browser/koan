# Pinned tabs are Chrome's pinned tabs plus a pinned URL, shown as rows; closing one sends it home

> Date: 2026-12-06 · Status: accepted with changes ([owner answers](2026-12-06-owner-answers-shell-base.md): tiles too, pins per profile, menu Close closes, unloaded greyed; built as [one list per profile](2026-12-06-pinned-set-per-profile.md)) · Decided by: agent, confirmed by owner

A pinned tab is Chrome's pinned tab (its state, order, history and restore are Chrome's) plus one thing Koan adds:
the pinned URL, the page it was pinned on, saved with the tab's navigation entries in Chrome's session. Closing a
pinned tab (Ctrl+W, close button, middle click) sends it back to its pinned URL, unloads it and selects the previous
tab; away from its page it shows a slash and a way back. Pinned tabs are rows above a line in the sidebar, not tiles;
a tab dragged across the line is pinned or unpinned. One kind of pin, no Essentials.

Why: with no Spaces, pinned tabs are what make the sidebar feel like Arc's or Zen's home. The smallest model that
gives that feel is the one that leans on Chrome: no Koan list of pins, no prefs, one hook to keep the URL in the
session (navigation extended info survives session rebuilds, restart, crash restore, reopen-closed-tab), one to
catch Ctrl+W. Rows carry what tiles can't (title, way home, unloaded state) and let a drag stay one element moving
to its place. Ruled out and why: [feature note](../features/pinned-tabs.md#why-this-model-and-what-was-ruled-out).

To confirm or change:

- Rows only, or tiles for a few favourites as well (Arc favourites / Zen Essentials, a second kind of pin)?
- Pins per window (Chrome) or the same pins in every window (Arc)?
- Reset-then-unload costs one background load of the pinned page when a tab away from home is closed; the
  alternative (unload now, open the pinned URL on next select) shows the old page's title until then.
- The tab menu's Close still closes a pinned tab for real (the way out besides unpinning).

Consequence / code: `src/browser/koan_pinned_tabs.{h,cc}`, `src/browser/koan_shell_events.cc`,
`shell/src/tab_strip/`, patches `chrome/browser/chrome_browser_main.cc`, `chrome/browser/ui/browser_commands.cc`,
`components/performance_manager/performance_manager_tab_helper.cc` (Webium discard). Feature note:
[pinned-tabs](../features/pinned-tabs.md).
