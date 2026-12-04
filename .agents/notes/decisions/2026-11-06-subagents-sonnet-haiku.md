# Subagents run on Sonnet or Haiku, chosen by how hard the task is

> Date: 2026-11-06 · Status: superseded by [Agent instructions are values and principles](2026-12-05-agent-instructions-are-values.md) · Decided by: owner

Subagents use Sonnet or Haiku at medium or high effort: Haiku/medium for mechanical work (greps, summaries, rebase-only checks), Sonnet/medium for normal reviews and checks, Sonnet/high for risky work (hook patches, lifetimes, crashes, security, upstream audits). Model and effort are always passed explicitly, and prompts point at files instead of pasting them.

Why: keep total tokens low without lowering Koan's quality.

Consequence / code: none; agent process only (`../history/agent-brief.md`). Not carried into `AGENTS.md` when the brief was archived on 2026-12-05.
