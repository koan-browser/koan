---
name: spaces-spike-2026-12-05
description: Spike result for Spaces as native profiles in one Webium window (pane per Space)
---

# Spaces spike: one window, one pane per profile (2026-12-05)

> Spaces were dropped the same day ([decision](../decisions/2026-12-05-no-spaces.md)); the code is deleted. Kept as the record
> of what worked and what didn't.

Design from [research](../research/spaces-profiles-swipe.md), option C: each Space is a normal `Browser` of its own
profile with its own Webium shell (a pane); one widget holds the panes and shows one. Behind `--koan-spaces`.

Works:

- A browser of another profile joins the open window (`koan::JoinSpaceFrame`) instead of opening its own; each pane
  keeps its own profile's tabs, omnibox and extensions. Alt+Shift+Left/Right switch (Ctrl+Alt+arrows belong to the
  Linux desktop's workspaces).
- The incoming pane is fully drawn when shown (no blank or stale frame in a 60 fps recording).

Learned:

- Sliding both panes at once tears: two Spaces' surfaces update out of step, so frames flicker between them. Only the
  incoming pane may move (it fades in and slides the last 48 px); this matches Dia, where the page swaps and only the
  sidebar slides.
- Webium's public `widget()` and its lookups by native window assume one Browser per widget; every one goes through
  `frame_widget()` and the pane registry now. `BrowserWindowFeatures::InitPostWindowConstruction` crashed on the null
  widget before that.
- Activation must not run while the joining window is being constructed (Webium's own `Show()` warns about it).
- Crash stacks in the container: crashpad catches the crash and gdb can't read registers under Rosetta. Use the
  minidump in `~/.config/chromium/Crash Reports/pending`, `out/Koan/minidump_stackwalk`, the load base from
  `/proc/<pid>/maps` (Rosetta loads at fixed addresses) and `llvm-symbolizer` (the symbol table survives
  `symbol_level = 0`).
- Motion is judged from a 60 fps ffmpeg recording of the desktop, not screenshots.

Gaps: closing the window's first Space takes the widget (and the other Spaces) with it; drag regions and the
permission anchor come from the first pane; session restore doesn't regroup panes; no shell API yet (indicator,
swipe, new Space, split out).
