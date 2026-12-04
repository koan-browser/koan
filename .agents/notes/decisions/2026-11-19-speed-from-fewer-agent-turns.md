# Agent speed comes from fewer, cheaper turns, done natively

> Date: 2026-11-19 · Status: accepted · Decided by: owner

Speed comes from cutting agent round trips: event-based settle and `act --snapshot`, `choose`, `koan shell`; native multi-step `act` batches that check pause and userNeeded before every step; interactive, scoped and diff snapshots with stable locators; the lease for background tabs; and an official ThinLTO+PGO build. Never a model-written JS runtime or raw CDP for agents. Speed is proven with measured calls and wall time on a real form flow.

Why: owner: "Ego's speed is a gimmick". Model turns dominate an agent's wall time, and a JS runtime or raw CDP would bypass Koan's checks.

Consequence / code: `src/cli/koan_cli_actions.cc`, `src/cli/koan_cli_batch.cc`, `src/cli/koan_cli_settle.cc`. Supersedes [The koan CLI does lifecycle; agent-browser does page actions](2026-11-07-cli-lifecycle-agent-browser-actions.md). Related: https://github.com/koan-browser/koan/pull/401, [koan-cli](../features/koan-cli.md).
