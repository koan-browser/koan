# Research upstream first, check statically, then push

> Date: 2026-11-10 · Status: accepted · Decided by: owner

Before coding, research in order: pristine Chromium (the extension point, every state, the Mac path), then Zen's source for behaviour and values, then Brave where it already solved the same Chromium problem. Zen and Brave are MPL-2.0: read them for design, never copy their code. A short plan (what upstream offers, what Zen and Brave do, the design, the hooks and their size) goes at the top of the PR before code is pushed. Check every Chromium API against the pinned source, then syntax-check each changed file, including Linux-guarded code with the guard off so nothing is unused on the Mac. Write the tests that are necessary, not a dump. The local checks (patch check, private-info check, script tests, clang-format, gn format, REBASE rows) must pass before pushing.

Why: builds take hours, so mistakes must be caught before a build; and copying MPL code into an MIT repo is not allowed.

Consequence / code: `scripts/ci/check_patches.sh`, `scripts/ci/check_private_info.py`, `scripts/ci/check_gn_format.sh`, `.github/workflows/mac-compile.yml`. Carried into `AGENTS.md` ("Evidence over assertion", "Working here").
