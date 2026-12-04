# Rethink every feature from scratch; port nothing by default

> Date: 2026-12-05 · Status: accepted · Decided by: owner

Koan is rethought in order: how agents work in the repo, then the base (Helium is proposed), then the shell, then
every feature. No feature of the current build is ported by default. Each is designed again from what it is for, on
the new base and shell; the feature notes on the current build stay as evidence of what was tried and what went
wrong. The list is in [product/roadmap.md](../product/roadmap.md).

Why: the current build grew to about 210k lines of C++ and 328 Chromium patches in seven weeks, is hard to iterate on,
and fails dozens of patches at every Chromium milestone. Porting it would carry those costs into the new design.

Consequence: `features/` notes describe the current build until a feature is rethought; then its note is rewritten
for the new design. Session: [2026-12-05](../sessions/2026-12-05-agent-setup-revamp.md).
