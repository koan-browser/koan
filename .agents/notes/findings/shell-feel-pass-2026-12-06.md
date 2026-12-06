---
name: shell-feel-pass-2026-12-06
description: First recorded feel pass of the Lit shell (Linux, Wayland): how it was recorded, what moved badly, what was fixed, and the traps in measuring it
---

# Shell feel pass (2026-12-06)

Owner asked for a feel pass with recordings. Dev build, `--koan-shell-source`, GNOME Wayland, 165 Hz panel.

## How it was recorded

CDP `Page.startScreencast` on the shell's `browser_ui` target, each frame saved with its timestamp and stitched into
a real-time mp4 (ffmpeg concat with per-frame durations), plus a `requestAnimationFrame` gap probe and
`long-animation-frame` entries. No screen takeover. The screencast includes the page surface.

Traps:

- **A hidden window measures nothing.** With the Koan window behind others, GNOME slows its frame callbacks: even a
  no-op shell change took ~32 ms to its second frame, and the screencast ran at ~30 fps. DOM-level timings (state
  applied, `updateComplete`) are valid there; frame timings and drop counts are not. Measure frames with the window in
  front.
- **Never press a tab row through CDP.** A press on a row starts the native tab drag session
  (`tabs_api::TabDragSession`), which watches real Aura mouse events; the synthetic release never ends it, so the
  next real pointer move "detaches" the tab into a Wayland window move with no button held, and Wayland kills the
  browser (`wayland_event_watcher.cc:330 Check failed: err == 32 || err == 104. Wayland protocol error`). Not a user
  path (a real press carries a real serial), but drag-out on Wayland is unverified with real input. Select tabs
  through the strip's `activateTab()` in tests.
- Hover sweeps over tab rows drop a few frames cold, noise-level warm; no long frames. Not pursued.

## Found and fixed

- **Tab selection waited on the core.** A click lit the row only after the core's event, 20-60 ms later
  (shell/AGENTS.md wants the same frame). Now pending in the click's frame, confirmed by the core, rolled back after
  1 s if never confirmed; the old tab's stale events don't undo it ([sidebar-tabs](../features/sidebar-tabs.md)).
- **Compact mode snapped.** The page jumped to its new width in one frame. Now it takes its new size at once and
  slides from its old left edge on the compositor (Web Animations, transform), with the sidebar's own slide
  ([compact-mode](../features/compact-mode.md)).
- **Bookmarks view overlapped the tab list mid-swap,** and on first open popped in at full opacity (created lazily,
  so no "before" state). Now the outgoing view fades fast, the incoming one a beat later, and `@starting-style` gives
  the new panel its hidden state ([bookmarks](../features/bookmarks.md)).
- **URL bar:** a click put the caret mid-URL (typing made `en.wgitikipedia.org`), and Esc emptied the bar (upstream's
  searchbox mixin is the NTP box's). Now a click selects all, Esc reverts, the next Esc goes to the page
  ([url-bar](../features/url-bar.md)). The site-info icon was drawn over the searchbox's own magnifier; fixed the
  same day.

Recordings stay in `.tmp/feel/out/` (not committed).
