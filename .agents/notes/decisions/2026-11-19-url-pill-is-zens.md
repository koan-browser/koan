# The URL pill carries Zen's extension actions, Copy link and Extensions button

> Date: 2026-11-19 · Status: accepted · Decided by: maintainer

The pill shows pinned extension actions with badges, Copy link with its toast, and an Extensions (sliders) button that opens Chromium's extensions menu. Copy link and Extensions fade in on sidebar hover and hide on an empty tab or while editing. Site permissions stay on the favicon's site panel.

Why: Zen's pill does this, and the single-toolbar layout has no toolbar row for extension actions.

Consequence / code: `src/browser/ui/views/koan_url_pill_buttons.h`. Related: https://github.com/koan-browser/koan/pull/400, [url-bar](../features/url-bar.md).
