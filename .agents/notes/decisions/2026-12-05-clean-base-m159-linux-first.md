# Start the new Koan clean on Chrome Stable M159, Linux first, built locally in a container

> Date: 2026-12-05 · Status: accepted · Decided by: owner

The new Koan starts from an empty `src/` and `patches/` on Chromium 159.0.8154.59 (Stable), not on the old M158 code.
The first base has only Webium on by default and the shell dev switch (four small hook patches). It is built and run
for Linux first, locally on a Mac in an x86-64 container under Rosetta (`scripts/linux-dev/`); the Mac build comes
later.

Why: nothing is ported, so the old 328 patches and their rebase backlog go. Webium at M159 matches Chromium's tip,
so the spike runs on current code. A local build gives a loop CI can't (a CI build of a new milestone takes about 16
hours); Linux in a container avoids installing Xcode and needs nothing on the Mac but Colima. Chromium's Linux
toolchain is x86-64 only, so the container is x86-64.

Consequence: branch `rethink/base`. The old code stays in git history and on `develop`. CI workflows and scripts
tied to the old code (packaging of the CLI, uBlock, updater, agent checks, ~60 files) break on this branch until
they are pruned or rewritten. Related: [shell](2026-12-05-shell-lit-webui-webium.md),
[dev switch](2026-12-05-shell-dev-switch-every-build.md), `shell/AGENTS.md`.
