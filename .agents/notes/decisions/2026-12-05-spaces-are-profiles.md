# Spaces are native Chrome profiles; swipe between them; a Space can have its own window

> Date: 2026-12-05 · Status: superseded by [no Spaces](2026-12-05-no-spaces.md) · Decided by: owner

Koan has Chrome's own tab groups in the sidebar, and on top of them Spaces in the Arc sense. Each Space is its own
native Chrome profile (its own cookies, history, extensions, logins). One window shows one Space at a time, and the
user swipes left and right (trackpad, keys) to move between them, with a smooth animation. Any Space can be split out
into its own window (personal in one, work in another) and joined back.

Why: the owner's model of how they browse (personal, work, agents kept apart), as Arc did it. Native profiles keep
each Space's data really separate, which Koan's trust value needs, and reuse Chrome's profile machinery instead of a
Koan-only container layer.

Consequence: research in [spaces-profiles-swipe](../research/spaces-profiles-swipe.md) recommends one OS window
holding one pane per Space (each a normal `Browser` of its profile, with its own shell), the sidebar sliding during
the swipe and the page swapping when it completes, and three one-day spikes before building. Tab groups are built
(the shell keeps a mirror of Chrome's tab tree; `shell/src/tab_strip/tab_tree.ts`).
