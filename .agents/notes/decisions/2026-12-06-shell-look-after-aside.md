---
name: 2026-12-06-shell-look-after-aside
description: Owner wants the shell's look, feel and vibe pulled from Aside's browser (aside.com), not its agent features; first pass took its shape and depth values
---

# Shell look after Aside (2026-12-06)

**Status:** accepted (direction by the owner; values are an agent's first pass, owner to review on screen)

Asked which Aside ideas to take (agent sign-in, approvals, activity log, built-in agent), the owner answered
"NAH. LOOKS. FEELS. VIBES": take how Aside looks and feels, not its features
([research](../research/aside-browser.md)).

Aside's frame is shadcn-based, like Koan's default look. Values read from its live HTML (computed styles of the
product mock on aside.com) and applied as shell tokens in `shell/src/motion.css`:

- Rows 32 px, 14 px text, radius 14 px; a selected row is a chip raised on a 0.5 px hairline with a small shadow,
  plus a lit top edge so it reads on dark (Aside is light-only).
- Tiles 40 px, radius 11 px, and the URL pill: recessed wells (6% tint, `inset 0 1px 3px` 8%).
- Page card radius 16 px on a 0.5 px hairline (20%) with a soft 8 px glow; gutter 6 px.
- Hairlines take the theme's text colour (`--color-toolbar-text`), so they hold in light and dark.

Not taken: Aside's font (Timeless Sans Grotesk, proprietary; the shell uses the system font, Geist is the shadcn
look's font in the old build and the candidate if the owner wants one shipped), its translucent window frame (needs
a transparent native window), and its layout (URL bar in the page card's header, Agents and Tasks sections).
