# Agents use the user's autofill, and never read the secrets

> Date: 2026-11-20 · Status: accepted · Decided by: owner

Owner: "I want agents to use my browser exactly the way I do. That means agents should be able to use my autofills but should not read those values (mainly for passwords)." `koan autofill <tab> @field --list` shows Chrome's suggestions as the dropdown's labels only (never a password, full card number, CVC or IBAN); `--pick` fills through Chrome's own autofill and password manager, as the user's click would. Whatever Chrome asks the user first (Touch ID, device password, a card's CVC) becomes `Koan.userNeeded` and the agent waits. Logins fill only on the site's own form. Secret fields read as "•••• (filled)"; a frame holding one Koan filled refuses script and value reads until it navigates or the field is cleared; screenshots paint over filled card fields, and a capture is refused if a field can't be located; an egress scrubber replaces every value Koan filled in every message to the agent (JSON, URL-encoded, base64). Agent tabs get no fill on load and no silent sign-in.

Why: the user's agents should work with their saved data, but a prompt-injectable agent must never hold a secret.

Consequence / code: `src/browser/agent/koan_agent_autofill.cc`, `src/cli/koan_cli_autofill.cc`, `CdpFacade::CollectCaptureMasks()` in `src/browser/agent/koan_agent_facade.cc`. Design: [agent-control §7.0](../design/agent-control.md) "Autofill for agents". Related: https://github.com/koan-browser/koan/pull/412, [agent-control](../features/agent-control.md), [koan-cli](../features/koan-cli.md).
