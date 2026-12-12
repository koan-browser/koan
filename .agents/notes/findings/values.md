# Values: standing lessons

Lessons Koan paid for. Each is a thing that went wrong, what it taught, and where it came from. Add one when a
mistake would otherwise repeat; keep it to what generalises.

## A static check that passes proves only what it checks

The Linux `clang -fsyntax-only` check passed code the Mac build rejected (#598, #705): Chromium's unsafe-buffers
plugin counted silent errors, and clang then skipped every unused-declaration warning. Only a real compile with the
real platform's flags settles it, which is why every C++ PR now gets "Mac compile (changed files)". A green check
that can't fail on the bug you care about is not evidence.

Source: [architecture/macos-ci.md](../architecture/macos-ci.md), "Why the Linux syntax check missed #705".

## Thin patch layers don't stay thin by themselves

On 2026-11-02 the review kept the fork because the patch layer was 76 patches and 578 upstream lines. A month later
it was 328 patches and about 3.3k lines, and M160 Beta failed 92 of them. Each feature added "just one small hook".
The cost of a patch is paid at every rebase, by whoever does the rebase, so it has to be weighed when the patch is
written, not when it breaks.

Source: [architecture-review-2026-11-02.md](architecture-review-2026-11-02.md),
[#731](https://github.com/koan-browser/koan/issues/731).

## Take values from source, not screenshots

Zen's sizes, timings and defaults are defined in its source and prefs; numbers fitted to screenshots were wrong more
than once and had to be redone. Read the source; use screenshots to confirm.

Source: [history/agent-brief.md](../history/agent-brief.md), "Zen parity rule".

## Work nobody is watching stops

On 2026-10-22 the agent threads settled when their runs finished and nothing ran for 11 days until the machine was
rebooted. Unattended agents need someone, or something, checking that work is still moving, and their results read.

Source: [history/status-2026-11-02.md](../history/status-2026-11-02.md), "Outage".

## Agent output is a claim until checked

Subagent summaries were sometimes only a first sentence, reviews doubted correct facts (that `ui::Layer` animations
run on the compositor), and notes written by agents went stale against the code. Read the full output, check claims
against source, and fix notes when the code moved.

Source: [history/subagents.md](../history/subagents.md).
