# Single toolbar is the default layout

> Date: 2026-10-19 · Status: accepted · Decided by: owner

Koan defaults to Zen's single-toolbar layout: nav buttons in the sidebar's top row, a URL pill with the favicon, and a focused omnibox that floats as a centred card. Compact mode plus single toolbar hides only the sidebar.

Why: the owner saw "the address bar is at the top, not like Zen". Real Zen 1.23.3b defaults to single toolbar and `zen.urlbar.behavior=floating-on-type`.

Consequence / code: `patches/chrome/browser/ui/views/tabs/vertical/vertical_tab_strip_top_container.cc.patch`, `scripts/e2e/layout.mjs`. Related: https://github.com/koan-browser/koan/issues/22, https://github.com/koan-browser/koan/pull/23, [window-chrome](../features/window-chrome.md), [url-bar](../features/url-bar.md).
