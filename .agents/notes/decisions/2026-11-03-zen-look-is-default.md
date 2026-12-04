# Zen's look is the default, shadcn an optional look

> Date: 2026-11-03 · Status: superseded by [shadcn is the default look](2026-11-11-shadcn-default-zen-optional.md) · Decided by: owner

As part of the Zen parity rule, the default look is Zen's (theme picker, glass, Zen's colours and onboarding), and shadcn/ui is only an optional look.

Why: Koan was to match Zen exactly, look included.

Consequence / code: `src/browser/ui/color/koan_look.cc` (`koan.look.style` defaulted to `zen`). Reversed [shadcn is the default look](2026-10-20-shadcn-default-look.md) of 2026-10-20. Related: https://github.com/koan-browser/koan/pull/97, [themes-look](../features/themes-look.md).
