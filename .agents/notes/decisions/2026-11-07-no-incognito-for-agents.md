# Agents never reach Incognito

> Date: 2026-11-07 · Status: accepted · Decided by: maintainer

There is no incognito capability. Every method and target resolves its profile and rejects off-the-record, guest and system profiles; agent tabs are created only in the original profile, and taking over an incognito tab is refused. A later capability would be per tab, with its own prompt and a stronger banner.

Why: `Target.getTargets` lists incognito pages and nothing upstream filters them, and Incognito is where users expect nothing to watch them.

Consequence / code: `src/browser/agent/`. Design: [agent-control §13 and §17.1](../design/agent-control.md) decision 5. Related: [agent-control](../features/agent-control.md).
