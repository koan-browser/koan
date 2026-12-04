# An official ThinLTO+PGO build, offered as a stable update only

> Date: 2026-11-20 · Status: accepted · Decided by: owner

Koan has an official build configuration (ThinLTO and PGO, `is_official_build`) in `out/KoanOfficial`, built on the Mac and offered to the user only as a stable update, not for every change.

Why: it is about 38% faster on Speedometer than the dev configuration; its link is too slow and heavy for every iteration.

Consequence / code: `build/koan-mac-official.gn`, `scripts/mac/build_official.sh`, [mac](../architecture/mac.md) "Official build". 0.0.1 shipped with it. Since builds moved to GitHub Actions on 2026-11-26 it has no place to run: it doesn't fit the hosted runners, so `release.yml` builds releases with the nightly configuration (`docs/RELEASING.md`, "Official builds"). Related: [updates](../features/updates.md).
