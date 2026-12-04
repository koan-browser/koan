# Zen's surfaces come from colours and the MultiContentsView card, not new views

> Date: 2026-10-19 · Status: accepted · Decided by: agent (reviewed)

The toolbar takes the frame colour through Koan's colour mixer (runs after Chrome's mixers, before custom themes), and the single page becomes a card using upstream split view's mechanism (insets plus rounded active contents). Only the active contents are rounded.

Why: no new views to maintain. Rounding `MultiContentsView`'s background too leaves black corners, because nothing is drawn behind it.

Consequence / code: `src/browser/ui/color/koan_color_mixer.cc`. Related: [themes-look](../features/themes-look.md), [window-chrome](../features/window-chrome.md).
