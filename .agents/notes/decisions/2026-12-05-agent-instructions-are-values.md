# Agent instructions are values and principles, not rules

> Date: 2026-12-05 · Status: accepted · Decided by: owner

`AGENTS.md` states Koan's values and principles, each with its reason. Concrete rules appear only as the natural
conclusions of a value, next to it. The old agent brief, a long list of dated rules (many superseded in place), is
archived in `history/`.

Why: agents are strong models. A rule list covers the cases its author thought of and goes stale as the project
changes; an agent that knows why can work out cases nobody listed, and can tell when two values conflict. The old
brief had grown into sections that overrode each other ("Superseded on ...: the rest of this section is kept for
history").

Consequence: when a new rule seems needed, first find the value it follows from and sharpen that; add a concrete
consequence only if the conclusion isn't obvious. Repo layout and the agent memory moved to `.agents/notes/` at the
same time ([session](../sessions/2026-12-05-agent-setup-revamp.md)). Code: `AGENTS.md`, `CLAUDE.md` (symlink).
