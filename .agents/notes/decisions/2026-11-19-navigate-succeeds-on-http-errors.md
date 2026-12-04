# Navigating to a page that returns an HTTP error succeeds

> Date: 2026-11-19 · Status: accepted · Decided by: maintainer

`koan navigate` answers `ok (HTTP 504 …)` with exit code 0 when the server returns an error status. A server that doesn't answer within 15 s (`--timeout`) gives `Koan.timeout`.

Why: the tab shows the server's page, which the agent can read; failing would hide it.

Consequence / code: `src/cli/koan_cli_settle.cc`. Related: https://github.com/koan-browser/koan/pull/401, [koan-cli](../features/koan-cli.md).
