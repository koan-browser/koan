# `koan` is the only way agents get into the browser

> Date: 2026-11-19 · Status: accepted · Decided by: maintainer

Agents never use AppleScript's "Allow JavaScript from Apple Events", a remote-debugging port or another browser. An agent on another machine runs `koan` on the Mac over ssh, by its full path, reusing one ssh connection or `koan shell`.

Why: only the `koan` gateway has the approval, the indicator, Stop and the scrubber; every other path bypasses them.

Consequence / code: `src/cli/koan_cli_skill.cc` (the guide), [Refuse remote debugging on the default profile](2026-11-07-refuse-remote-debugging-on-default-profile.md). Related: https://github.com/koan-browser/koan/pull/397, [koan-cli](../features/koan-cli.md).
