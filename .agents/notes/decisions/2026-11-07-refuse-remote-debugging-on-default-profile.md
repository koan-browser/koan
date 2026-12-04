# Koan refuses remote debugging on the default profile, as Chrome 136+ does

> Date: 2026-11-07 · Status: accepted · Decided by: maintainer

`--remote-debugging-port` and `--remote-debugging-pipe` are refused on Koan's default profile. This shipped first and alone, before any agent-control code.

Why: Chrome 136+ blocks them there because any local process could otherwise drive the user's logged-in browser; Koan had the gap. Agents get in only through Koan's own gateway, where the user approves them.

Consequence / code: `patches/chrome/browser/devtools/remote_debugging_server.cc.patch`, `scripts/tests/test_remote_debugging_patch.py`. Design: [agent-control §3.2 and §17.1](../design/agent-control.md) decision 1. Related: https://github.com/koan-browser/koan/pull/186, [agent-control](../features/agent-control.md).
