# macOS only, for the owner's own use, with no official releases

> Date: 2026-11-02 · Status: superseded by [Tagged alpha releases](2026-11-20-tagged-alpha-releases.md) and [Linux ships as a Flatpak nightly](2026-11-26-linux-flatpak-nightly.md) · Decided by: owner

Koan's scope is Apple Silicon Macs, for the owner's own use, with no official releases. The app comes from the macOS CI `.dmg` (a nightly built by GitHub Actions on free runners) or a local Mac build. Linux packaging (PR #13) is closed and Windows (#5) is not planned.

Why: the goal was an app that runs on the owner's Mac and stays in sync with Chromium releases; the owner confirmed the scope during the architecture review.

Consequence / code: `.github/workflows/macos.yml`, [macos-ci](../architecture/macos-ci.md). Releases started on 2026-11-20 and Linux joined on 2026-11-26. Related: https://github.com/koan-browser/koan/issues/69, https://github.com/koan-browser/koan/pull/70, [architecture review](../findings/architecture-review-2026-11-02.md).
