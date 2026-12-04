# A paused agent resumes by itself once the user stops using its tab

> Date: 2026-11-20 · Status: accepted · Decided by: owner

When the user clicks or types in a tab an agent drives, the agent pauses, and carries on by itself once they stop, from where they left the page. If the user left the tab, it resumes after N seconds without input (Settings > Agent Control, 5 s by default, 2 to 60, on by default; off means wait for Hand back). If they are still on the tab, the pill counts down "<agent> continues in 5s · Keep paused · Hand back". Mouse movement restarts the wait but never pauses. Only a pause from input in the page resumes by itself; Take over, Keep paused, focus in a password or payment field, a page asking for the user, an interstitial, a dialog or a permission prompt hold until Hand back. Resuming sends `Koan.resumed`, which makes old refs stale, and `koan wait <tab> --resumed` returns a fresh snapshot.

Why: the owner's principle that agents use the browser as the user does; a brief touch of the tab shouldn't leave the agent stalled until the user remembers Hand back.

Consequence / code: `src/browser/agent/koan_agent_auto_resume.cc`, `scripts/e2e/agent_indicator.mjs`. Related: https://github.com/koan-browser/koan/pull/408, [agent-control](../features/agent-control.md).
