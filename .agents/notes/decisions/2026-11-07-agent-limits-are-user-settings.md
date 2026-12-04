# Agent control's limits are user settings with safe defaults

> Date: 2026-11-07 · Status: accepted · Decided by: owner

Awake agent tabs (4, 1 to 16), fewer awake tabs in Low Power Mode on battery (on, half, minimum 1), approval requests per minute (3, 1 to 10) and failed attempts before a 5-minute block (5, 1 to 20) are settings. Out-of-range or corrupt values fall back to the default; 0 and "unlimited" are never accepted. One prompt on screen at a time and the pre-auth limits stay fixed. A change applies to new connections and leases only.

Why: the right numbers depend on the user's machine and agents; hard limits would be wrong for someone, and no limit at all lets a process spam prompts or wake every tab.

Consequence / code: `src/browser/koan_prefs.h` (`kAgentControlMaxPromptsPerMinute` and neighbours), Settings > Agent Control (`src/browser/ui/webui/koan_settings_rows.cc`). Design: [agent-control §17.1](../design/agent-control.md) decision 23. Related: [agent-control](../features/agent-control.md).
