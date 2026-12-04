# Agent Spaces are containers inside the user's profile

> Date: 2026-11-10 · Status: superseded by [Agents use the browser as the user does](2026-11-11-agents-use-browser-as-user-does.md) · Decided by: owner

An agent Space is a container: its own `StoragePartition` (cookies, storage, cache, service workers, renderer processes) inside the user's profile, shown as a Space in the user's sidebar. The agent's tabs share none of the user's logins or site data, and the user still watches them in place, in split view, or popped out.

Why: of six options compared (tab groups in the profile, DevTools off-the-record contexts, a profile per agent, containers, a separate browser instance, an "Agents" profile), containers won on daily use, on Zen parity (Zen gives each workspace a container) and on cost.

Consequence / code: `src/browser/containers/`, audit `../upstream/containers.md`. Containers remain the mode when "Your logins" is off, for saved containers and inside strict mode; only "container by default" was reversed on 2026-11-11. Design: [agent-control §7](../design/agent-control.md). Related: [agent-control](../features/agent-control.md).
