# Builds run only in GitHub Actions

> Date: 2026-11-26 · Status: accepted · Decided by: maintainer

Nothing is built on the Mac or on Linux by agents, and the Mac build loop is on hold. The macOS and Linux nightlies build `develop`; the `macos-build` and `linux-build` labels build a pull request's head once; every PR that changes C++ also gets "Mac compile (changed files)". Static checks still run locally before pushing.

Why: not recorded in the notes. Context: the Mac loop needed the owner's Mac, the shared Linux checkout serialised every agent behind one lock, and CI already built both platforms' nightlies.

Consequence / code: `.github/workflows/macos.yml`, `.github/workflows/linux.yml`, `.github/workflows/mac-compile.yml`, [macos-ci](../architecture/macos-ci.md), [linux-ci](../architecture/linux-ci.md). Supersedes [Every build and test runs on the owner's Mac](2026-11-03-mac-only-builds.md). Related: https://github.com/koan-browser/koan/pull/491.
