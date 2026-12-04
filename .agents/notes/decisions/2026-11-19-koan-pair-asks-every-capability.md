# koan pair asks for every capability by default

> Date: 2026-11-19 · Status: accepted · Decided by: maintainer

A plain `koan pair` requests `space`, `observe`, `read`, `drive` and `keep-awake`. The approval dialog shows one switch per capability, each on, so the user can untick any; every take-over still asks per tab. `--capabilities` narrows the request. Settings has no per-agent capability switch: re-pairing changes capabilities, and the guide never sends agents to a switch that doesn't exist.

Why: it follows "agents use the browser as the user does". Before, a plain `koan pair` requested nothing, so an agent following the guide failed at `koan take-over` with `Koan.notPermitted (capability drive)`.

Consequence / code: `PairCapabilities()` in `src/cli/koan_cli_args.h`, `src/browser/agent/koan_agent_approval_dialog.cc`. Reverses `observe` off by default ([agent-control §5.3, §17.1](../design/agent-control.md) decision 17). Extends [Agents use the browser as the user does](2026-11-11-agents-use-browser-as-user-does.md). Related: https://github.com/koan-browser/koan/pull/397, [koan-cli](../features/koan-cli.md), [agent-control](../features/agent-control.md).
