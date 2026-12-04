# Change upstream through small hook patches, not chromium_src shadowing

> Date: 2026-10-18 · Status: accepted · Decided by: maintainer

Upstream Chromium is changed only through hook patches in `patches/<upstream path>.patch`: a few lines each that call into `//koan`. Brave-style `chromium_src` shadowing is not used for now.

Why: `chromium_src` shadowing changes include paths globally and forces a full rebuild; the patch set was ~30 lines at the time. The original note said to revisit past ~30 patched files, and the 2026-11-02 architecture review said to re-evaluate during the #86 rebase.

Consequence / code: `patches/` (328 patch files as of 2026-12-05, well past the ~30-file revisit point; no re-evaluation is recorded), one row each in `docs/REBASE.md`. Original design: `../design/phase1-sidebar-compact.md` §1.3. Rules on patch size: [Upgrade-safe code](2026-11-06-upgrade-safe-code.md).
