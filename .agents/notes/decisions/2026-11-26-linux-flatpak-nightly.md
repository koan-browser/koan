# Linux x86_64 ships as a Flatpak nightly built by CI

> Date: 2026-11-26 · Status: accepted · Decided by: owner

Koan builds for Linux x86_64 in GitHub Actions as chained jobs on free runners, with incremental nightlies, and ships as a Flatpak (`dev.koan.Koan`) under the rolling `nightly-linux` pre-release.

Why: the owner decided to take Linux on as a product platform, taking over the contributed PR #442 as #466.

Consequence / code: `.github/workflows/linux.yml`, `flatpak/`, [linux-ci](../architecture/linux-ci.md). Supersedes the "macOS only" part of [macOS only, no official releases](2026-11-02-macos-only-no-official-releases.md); Linux parity followed on 2026-11-27 ([One product on macOS and Linux](2026-11-27-one-product-macos-and-linux.md)). Windows is still not planned. Related: https://github.com/koan-browser/koan/pull/442, https://github.com/koan-browser/koan/pull/466, [updates](../features/updates.md).
