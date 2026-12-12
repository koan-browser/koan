# shadcn is the default look; Zen's look is an option

> Date: 2026-11-11 · Status: accepted · Decided by: owner

`koan.look.style` defaults to shadcn; Zen's look stays selectable in Settings. Profiles that never chose a look get shadcn; one that explicitly picked a style keeps it. The welcome headline became "The only browser you need".

Why: the owner's call; PR #296 records no further reason. It returns to the plan of #48 (2026-10-20).

Consequence / code: `src/browser/ui/color/koan_look.cc`, `src/browser/ui/color/koan_shadcn_color_mixer.cc`, unit test `KoanShadcnTest.DefaultLookIsShadcn`. Supersedes [Zen's look is the default](2026-11-03-zen-look-is-default.md). Related: https://github.com/koan-browser/koan/issues/48, https://github.com/koan-browser/koan/pull/296, [themes-look](../features/themes-look.md), [welcome](../features/welcome.md).
