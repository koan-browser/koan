# Agent control is on by default ("Agent ready"), and free when idle

> Date: 2026-11-07 · Status: accepted · Decided by: owner

The master switch is "Agent ready", on by default (it was off by default in the draft). It costs nothing while no agent is connected. The first-contact approval prompt stays mandatory. No listener starts in Incognito, Guest or a non-default user-data-dir unless turned on there. The indicator ships before or with anything that makes the default-on gateway reachable. On battery in Low Power Mode, agents get half the awake-tab budget and no always-live tabs.

Why: an agent should be able to find and pair with Koan without the user first digging for a setting; the prompt, not the switch, is what protects the user.

Consequence / code: `koan.agent_control.enabled` (`prefs::kAgentControlEnabled`, `AgentReadyByDefault()` in `src/browser/koan_prefs.cc`), `src/browser/agent/koan_agent_service.cc`. Design: [agent-control §17.1](../design/agent-control.md) decision 22. Related: [agent-control](../features/agent-control.md).
