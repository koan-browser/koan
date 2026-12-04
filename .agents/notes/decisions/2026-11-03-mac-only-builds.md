# Every build and test runs on the owner's Mac through the Mac build loop

> Date: 2026-11-03 · Status: superseded by [Builds run only in GitHub Actions](2026-11-26-builds-only-in-ci.md) · Decided by: owner

No Linux builds or e2e runs by agents: the shared Linux build scripts refuse. Agents may run a quick `clang -fsyntax-only` check on the Linux checkout. Every build and test runs on the owner's Mac through one Mac build loop thread, which keeps one integration branch built from the active PR heads and checks logs and crash reports after each pass. Nothing counts as done until it has passed on the Mac. While the owner is at the Mac, builds run at low priority and UI testing pauses.

Why: the product was macOS only, and Linux runs had missed Mac-only bugs.

Consequence / code: [mac](../architecture/mac.md). Superseded the "run builds detached on Linux" rule. Related: https://github.com/koan-browser/koan/issues/51.
