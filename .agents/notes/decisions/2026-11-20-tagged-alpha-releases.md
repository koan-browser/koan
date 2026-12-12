# Koan publishes tagged alpha releases

> Date: 2026-11-20 · Status: accepted · Decided by: maintainer

Koan ships tagged releases for early testers (`vX.Y.Z-alpha.N`, SemVer in `VERSION`, Chromium's version in the title), each a full GitHub release marked Latest; only the rolling nightly is a pre-release. 0.0.1 (Alpha) shipped on 2026-11-20; from 0.0.2 on, GitHub Actions builds and publishes releases.

Why: early testers need a versioned build they can install and update in the app (`docs/RELEASING.md`, "Channels").

Consequence / code: `docs/RELEASING.md`, `.github/workflows/release.yml`, `VERSION`, `src/version/koan_version.py`. Supersedes the "no official releases" part of [macOS only, no official releases](2026-11-02-macos-only-no-official-releases.md). Related: https://github.com/koan-browser/koan/pull/422, https://github.com/koan-browser/koan/pull/433, [updates](../features/updates.md).
