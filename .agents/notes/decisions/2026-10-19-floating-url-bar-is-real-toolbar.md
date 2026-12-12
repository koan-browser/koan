# The floating URL bar is the real toolbar, narrowed

> Date: 2026-10-19 · Status: accepted · Decided by: agent (reviewed)

While the omnibox has focus in single toolbar or compact mode, the top container (already in the overlay view) is laid out as a centred card and every `ToolbarView` child except `LocationBarView` is hidden. Koan observes the top container and toolbar bounds to undo BrowserView's full-width layout. There is no second omnibox. #36 moved this into `KoanUrlBarController`.

Why: everything Chrome's omnibox does keeps working, and the suggestions popup anchors to the location bar by itself.

Consequence / code: `src/browser/ui/views/koan_url_bar_controller.cc`. When it floats: [A pill click never floats the URL bar](2026-11-11-pill-click-never-floats-url-bar.md). Related: https://github.com/koan-browser/koan/issues/22, https://github.com/koan-browser/koan/issues/36, [url-bar](../features/url-bar.md).
