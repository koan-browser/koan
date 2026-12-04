# Write every change so the next Chromium rebase is mechanical and breaks loudly

> Date: 2026-11-06 · Status: accepted · Decided by: owner

Koan must keep taking Chromium Stable releases safely. So: prefer upstream extension points (observers, delegates, `KoanBrowserViewController` hooks, prefs, policies, feature overrides, colour mixers, command handlers) over patches, and say in the PR why none fits when patching. Keep patches tiny: a call into `//koan`, never copied upstream logic, stable context, a `docs/REBASE.md` row each. Reference upstream features, prefs, commands and IDs by C++ symbol, and guard any upstream behaviour Koan relies on with a test named in the REBASE row. No private poking (friends, casts, walking the view tree by class name) unless a test guards it. No `#if CHROMIUM_VERSION` forks. Reviews list new and changed patches with their size and flag breaks of these rules.

Why: a rename or behaviour change upstream must fail at compile or test time, not silently in a user's hands, and every patched line is paid for again at each rebase.

Consequence / code: `docs/REBASE.md`, `src/browser/koan_feature_overrides.cc`, `scripts/ci/check_patches.sh`. Carried into `AGENTS.md` ("Chromium is the foundation"). Refines [Change upstream through small hook patches](2026-10-18-hook-patches-not-chromium-src.md).
