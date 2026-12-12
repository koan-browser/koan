---
name: aside-browser
description: Aside (aside.com), a YC agent browser on Chromium, read 2026-12-06 from its own site and docs; what it does for agents and passwords, and what Koan could take
---

# Aside (aside.com), read 2026-12-06

Sources: aside.com, its launch post (`/blog/aside-raises-6m-seed-round`), `/blog/how-to-use-aside`,
`/features/password-manager`, `docs.aside.com/help/password-manager`, `/blog/aside-vs-claude-in-chrome`. Company
claims, not checked: Chromium-based, macOS and Windows (no Linux), YC F25, $6M seed (Dec 2026), 250k users, $4M ARR.

## What it is

An AI browser whose own agent works in the user's signed-in sites ("anything you do in a browser"), with no
integrations. Other agents (they name Muse, Grok Bot) can drive its browser too, and a Claude Pro/Max plan can be
connected as the model. Cloud agents run 24/7 and hand off to the device (early access).

## Trust model (the parts that matter to Koan)

- **Every task opens in a tab you can watch.** Same as Koan's agents-in-their-own-tabs rule.
- **Final confirm:** payments, posts and messages wait for the user's approval; a per-task toggle, off by default.
- **Aside Vault:** a password manager built in. At a sign-in page the agent asks for a login *action*; the browser
  checks the URL and the policy and autofills. The agent never receives the password. Passkey, FIDO2 and TOTP
  prompts go to the human. Unlock with Touch ID or Windows Hello.
- **Access policy for AI agents:** Always allow / While unlocked / Never, overridable per login; never in
  Incognito. An audit log shows what the agent used, when and why.
- **Memory:** local Markdown files the user can read and edit; optional summaries of browsing ("context
  awareness").
- Side panel on Cmd/Ctrl+E carries the current page into a task.
- **Keys** (`docs.aside.com/help/browser-basics`, 2026-12-06): Cmd/Ctrl+S sidebar, Cmd/Ctrl+E Ask Aside,
  Cmd/Ctrl+Shift+E new task, Cmd/Ctrl+Shift+C copy URL, Cmd/Ctrl+Shift+\ split tab, Cmd/Ctrl+Shift+- split tab
  "alternate", Cmd/Ctrl+Shift+T reopen tab; Ctrl+1-9 switches profile on the Mac. No unsplit or Inspect key
  documented. Users can rebind Aside's keys; a key a website also uses runs on the second press. Koan took the split
  keys for the Mac ([decision](../decisions/2026-12-06-mac-keys-after-aside.md)).

## Against Koan

- Koan's agents are guests from outside (OpenCode Browse); Aside's main agent is its own, with outside agents a
  second path. Koan has no model, memory or task box, by design so far.
- Koan's open password gap ([agents](../features/agents.md), Open questions) is the problem Aside sells against.
  Its shape is the answer to borrow: the agent never reads a password field; signing in is a browser action that
  fills from Chrome's own password manager after a policy check. That still needs the Blink change Koan already
  scoped (password values hidden from DevTools evaluation and extension worlds), because without it an agent can
  read what was filled.
- "Final confirm" for payments, posts and messages has no Koan equivalent. Detecting those actions reliably is the
  hard part; Aside's toggle is per task and off by default.

## Look (read from the live HTML)

shadcn tokens (`--radius` .625rem, `--surface-primary/secondary/tertiary` white at 100/85/55%). Window frame
`rgba(246,246,246,.75)`, radius 22.4 px, `border-glass` (inset 1 px white 80%, 0.5 px ring 20%, large drop). Sidebar
224 px, 14 px text at weight 450, rows 32 px with 2 px gaps, section labels 13 px/500 muted. Selected row: white
85%, radius 14 px, 0.5 px ring 8.8% + `0 1px 2px` 5%. Tiles 40 px, radius 11.2 px, black 6% with an inset shadow.
Page card margin 4 px, radius 16.8 px, gray-50, hairline and `0 0 8px` 8%. URL bar in the card's 42 px header. Pills
and segmented controls are full capsules. Font: Timeless Sans Grotesk (proprietary), Geist Mono for code.
What Koan took: [decision](../decisions/2026-12-06-shell-look-after-aside.md).
