# An agent is approved per client, by key, until revoked or 30 days pass

> Date: 2026-11-07 · Status: accepted · Decided by: maintainer

Each agent program is approved once in a native prompt and stays approved until the user revokes it, or 30 days pass. The approval is bound to the paired executable and its ancestor chain, and each connection proves itself with a keypair signature (Ed25519); the browser keeps the public key, never a shared secret, and the client records are bound to the OS keychain (`os_crypt`). Strict mode is an option for users who want more.

Why: a per-connection prompt would be ignored after a day; a shared secret in the browser's data would let any same-user process authenticate.

Consequence / code: `src/browser/agent/koan_agent_auth.h` (`kClientExpiry`), `src/browser/agent/koan_agent_approval_dialog.cc`, `prefs::kAgentControlStrict`. Design: [agent-control §5 and §17.1](../design/agent-control.md) decisions 3 and 16. Related: [agent-control](../features/agent-control.md).
