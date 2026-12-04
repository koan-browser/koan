# The final payment click is the user's

> Date: 2026-11-21 · Status: accepted · Decided by: maintainer

After filling a payment form, an agent never clicks the last Pay, Place order, Buy or Confirm button, even when the user asked it to buy. It stops, tells the user what is ready (amount, card or account as the page shows them) and hands the tab over. This holds until the owner decides on "ask before paying"; it may become a setting ("let agents pay").

Why: a purchase can't be taken back, and section 9.4 already hands sign-in and payment surfaces to the user.

Consequence / code: a rule in the `koan skill` guide (`src/cli/koan_cli_skill.cc`), not enforced in the browser yet. Related: [agent-control](../features/agent-control.md), [koan-cli](../features/koan-cli.md).
