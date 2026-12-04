# Follow Chromium release branches

> Date: 2026-11-02 · Status: accepted · Decided by: maintainer

Koan pins a release tag of a Chromium milestone, never a main commit. It takes every Beta and Stable point release, and rebases onto each new milestone within about 2 weeks of it reaching Stable. A scheduled job watches chromiumdash and runs the patch check against new versions. The first move was to the M158 release branch (158.0.8127.2).

Why: a daily-driver browser needs Chrome's weekly security fixes, and a trunk snapshot gets none.

Consequence / code: `CHROMIUM_VERSION`, `scripts/update_chromium.sh`, `docs/REBASE.md`, [chromium-releases](../architecture/chromium-releases.md). Supersedes [Track Chromium main](2026-10-18-track-chromium-main.md). Found by the [architecture review](../findings/architecture-review-2026-11-02.md). Related: https://github.com/koan-browser/koan/issues/86, https://github.com/koan-browser/koan/pull/89.
