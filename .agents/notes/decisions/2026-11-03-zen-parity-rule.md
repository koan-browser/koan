# Port Zen from its source and match it exactly, built better

> Date: 2026-11-03 · Status: superseded by [Koan no longer tracks Zen parity](2026-11-21-no-zen-parity.md) · Decided by: owner

Owner: "Use Zen, go through their source code and implement it better in Koan." For every feature, read Zen 1.24b's source first and copy its behaviour, layout, sizes, timings and defaults exactly, taking formulas and values from the source, never fitting numbers to screenshots. Check against real Zen on the owner's Mac. "Better" means the same look and behaviour built better: native, no flicker, fewer bugs, edge cases handled and tested; not a different design.

Why: Koan's product was Zen's UX on Chromium, and earlier work had guessed values from screenshots.

Consequence / code: `docs/ZEN_PARITY.md`; reference captures in `../research/zen/`. The look part is its own decision: [Zen's look is the default](2026-11-03-zen-look-is-default.md). The rule to take values from source rather than screenshots outlived it and is in `AGENTS.md`.
