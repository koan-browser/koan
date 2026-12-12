# shadcn/ui is Koan's default look, Zen's look an option

> Date: 2026-10-20 · Status: superseded by [Zen's look is the default](2026-11-03-zen-look-is-default.md) · Decided by: maintainer

Koan's default look becomes shadcn/ui's design system, with Zen's look kept as a second style. Behaviour, layout and shortcuts stay Zen's. Work starts after the theme picker (#41), and all new UI takes colours and radii from tokens.

Why: one token layer lets the whole UI be restyled in one place.

Consequence / code: replaced on 2026-11-03 by the Zen parity rule, then restored on 2026-11-11 by [shadcn is the default look](2026-11-11-shadcn-default-zen-optional.md). Related: https://github.com/koan-browser/koan/issues/48, [themes-look](../features/themes-look.md).
