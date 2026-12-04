# Koan's own logic gets unit and browser tests, not only e2e scripts

> Date: 2026-11-02 · Status: accepted · Decided by: maintainer

Pure logic gets `koan_unittests`; state kept in the browser's objects (Spaces, pinned tabs, the session) gets `koan_browsertests`. CDP end-to-end scripts stay for UI behaviour.

Why: the architecture review found only 31 CDP e2e scripts and no unit or browser tests, so logic and restore paths had no fast, targeted check.

Consequence / code: `scripts/test_unit.sh`, `scripts/test_browser.sh`, `*_unittest.cc` next to the code; CONTRIBUTING.md, "Which test to write". Related: https://github.com/koan-browser/koan/issues/87, [architecture review](../findings/architecture-review-2026-11-02.md).
