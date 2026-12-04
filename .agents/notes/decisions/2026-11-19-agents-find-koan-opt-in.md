# Agents find Koan through an opt-in setup, never silent writes

> Date: 2026-11-19 · Status: accepted · Decided by: maintainer

Settings > Agent Control > "Set up agents" links `~/.local/bin/koan` and writes the small `koan-browser` skill only into installed agents' skill folders, only on click, with Remove. `npx skills add koan-browser/koan` installs the repo copy. The entry skill says only "run `koan skill`", so the guide always matches the installed version.

Why: ego wrote into up to 48 folders, including those of agents that weren't installed, and users complained.

Consequence / code: `src/browser/agent/koan_agent_setup.cc`, `skills/koan-browser/SKILL.md`, `src/cli/koan_cli_skill.cc`. Replaces "skill installed from settings only" ([agent-control §17.1](../design/agent-control.md) decision 10) by adding the `npx skills` path. Related: https://github.com/koan-browser/koan/pull/397, [koan-cli](../features/koan-cli.md), [agent-control](../features/agent-control.md).
