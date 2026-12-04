# The dev switch that loads the shell from outside the binary ships in every build

> Date: 2026-12-05 · Status: accepted · Decided by: owner

Every Koan build, release included, has a command-line switch that loads the shell from a folder or a localhost dev
server instead of the copy built into the binary. Off unless Koan is started with it.

Why: one binary means the nightly `.dmg` is the core for shell development, with no second full CI build for a dev
variant. Someone who can start Koan with custom flags can already load extensions the same way.

Consequence: the switch is the only way shell code enters from outside the binary, so it stays explicit (a flag,
never a pref or a setting) and never on by default. Related:
[shell decision](2026-12-05-shell-lit-webui-webium.md), `shell/AGENTS.md`.
