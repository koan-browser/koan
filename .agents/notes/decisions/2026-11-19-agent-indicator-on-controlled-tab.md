# The agent pill shows only on the tab an agent controls

> Date: 2026-11-19 · Status: accepted · Decided by: maintainer

The pill ("<agent> is controlling this tab · Take back / Take over · Stop", with an accent border) shows only on a tab an agent holds. Elsewhere there is a sidebar chip (name, "N waiting", a menu to go to the agent's tabs or Stop all), a corner dot when compact mode hides the sidebar, and dots on agent tabs in the tab list. Next: a menu-bar item and notifications.

Why: the owner saw the old pill on every tab. Agents must stay visible in every layout, but a banner on tabs they don't touch is noise; and the lease lets agents work behind hidden windows, where in-window marks can't be seen.

Consequence / code: `src/browser/ui/views/koan_agent_indicator.cc`, `src/browser/agent/koan_agent_indicator_logic.cc`, `scripts/e2e/agent_indicator.mjs`. Related: https://github.com/koan-browser/koan/pull/398, [agent-control](../features/agent-control.md).
