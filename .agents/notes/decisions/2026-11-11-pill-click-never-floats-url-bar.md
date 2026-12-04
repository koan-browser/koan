# A pill click never floats the URL bar

> Date: 2026-11-11 · Status: accepted · Decided by: agent (reviewed)

Clicking the URL pill edits the address in place over the pill, even once the user starts typing. The bar floats as a centred card only when opened with the keyboard (Ctrl/Cmd+L, Ctrl/Cmd+T).

Why: Zen's `#openPopover` decides once, when the bar opens. This reverses #36's "floats on the first keystroke".

Consequence / code: `src/browser/ui/views/koan_url_bar_controller.cc` (`UpdatePlacementOnInput`), `scripts/e2e/layout.mjs`, `scripts/e2e/urlbar.mjs`. Refines [The floating URL bar is the real toolbar](2026-10-19-floating-url-bar-is-real-toolbar.md). Related: https://github.com/koan-browser/koan/issues/36, https://github.com/koan-browser/koan/pull/96, [url-bar](../features/url-bar.md).
