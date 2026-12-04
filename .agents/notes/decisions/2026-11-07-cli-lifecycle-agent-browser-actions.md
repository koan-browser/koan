# The koan CLI does lifecycle and the relay; agent-browser does page actions

> Date: 2026-11-07 · Status: superseded by [Speed comes from fewer, cheaper agent turns](2026-11-19-speed-from-fewer-agent-turns.md) · Decided by: maintainer

The `koan` CLI pairs, opens and ends tasks, and relays CDP; page actions (clicks, typing, snapshots) are left to the existing agent-browser tool. The CLI is built with the Chromium tree's own toolchain, so users need no extra installs; the design author chose C++ (two GN targets, `koan` and `koan-relay`).

Why: reuse an existing page-action tool instead of building one, and ship one binary with the app.

Consequence / code: the C++ CLI stands (`src/cli/`). Page actions moved into the browser and `koan` itself (`snapshot`, `act`, `choose`, `koan shell`) in phase 3. Design: [agent-control §11.2, §12 and §17.1](../design/agent-control.md) decisions 4 and 12. Related: [koan-cli](../features/koan-cli.md).
