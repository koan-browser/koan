---
name: koan-browser
description: Use Koan, the user's own web browser, through OpenCode Browse (the `browse` CLI or its MCP server). Open background tabs of your own that use the user's logins, read and act on pages, and work in a tab the user lends you. Use when a task needs a real, signed-in browser, or the user mentions Koan or their browser.
---

# Koan, the user's browser

Koan is the user's web browser, a Chromium. Agents use it through
[OpenCode Browse](https://github.com/anomalyco/browse): its `browse` CLI or
MCP server talks to the Browse extension in Koan. Koan has no agent command
of its own; never use a remote debugging port or desktop automation instead.

- Follow Browse's own instructions (its MCP server serves them, and the CLI has
  its own help); the commands are the same as in any Chromium. What Koan adds
  is below.
- If `browse` reports no browser or no pairing, ask the user to install the
  Browse extension in Koan and run `browse pair` (docs/USAGE.md, "Agent
  control"). Don't try to set it up yourself.
- Your tabs open in the background, in a collapsed "Agents" group; the user
  keeps working in theirs and sees a dot on every tab you drive.
- You can drive only the tabs you opened, tabs their pages opened, and tabs the
  user lends you. Koan refuses the user's other tabs: when you need one, ask the
  user to lend it ("Let agent use this tab" in the URL bar or the tab menu).
- The user can stop you in a tab at any time. A stopped tab refuses you until
  the user lends it again; don't retry, ask.
- Tabs you opened are not restored after Koan restarts.
