---
name: shell-popover-placement-2026-12-07
description: Why shell popovers ran off the bottom of the window, the shared placePopover helper that fixes it, and why native menus already flip
---

# Shell popovers off screen (2026-12-07)

Reported: menus near the bottom of the window sometimes went off screen.

## Cause

Each shell popover placed itself by hand, each differently:

- Bookmark row menu (`bookmarks_panel.ts` `openMenu_`) flipped above the click point, but measured with
  `getBoundingClientRect()` while its open animation was still at `scale(0.96)` and had no height cap. From the row's
  ⋮ it flipped above a point 4 px under the button, so it covered the button.
- Downloads card sat at a fixed `bottom` above its button, with no flip and nothing keeping its top on screen.
- Bookmark editor took `left`/`top` from its anchor with no clamping at all.

## Fix

`shell/src/popover_place.ts` `placePopover(el, anchor, {prefer, align, gap})`, used by all three. Rules:

- Tries the preferred side and flips when the other side has more room.
- Clamps x to the window, 6 px clear of the edges.
- Caps `max-height` to the room it got, so the popover scrolls (`overflow-y: auto`, rows `flex-shrink: 0`).
- Measures with `offsetWidth`/`offsetHeight`, which ignore the open animation's transform.
- Sets `transform-origin` and `data-side`, so the entrance grows from the anchor and moves the right way:
  `koan-card-in-above` and `koan-card-in-below` in the editor and downloads CSS.

Each popover CSS also caps `max-width` to the window. Any new shell popover should call `placePopover` after
`showPopover()` rather than set `left`/`top` itself.

CSS anchor positioning (`position-try-fallbacks: flip-block`) would do this without JS. It is not used here for two
reasons. The editor's anchor (the URL pill slot) lives in a different shadow root, and anchors don't cross shadow
roots. And a point anchor (right click) has no element to anchor to.

## Native menus

The app menu, back/forward, extension context and tab context menus are Views menus anchored on the shell button's
screen bounds (`webui_browser_page_handler.cc`, `webui_toolbar_extensions_container.cc`,
`tab_context_menu_adapter_impl.cc`). They need no change:

- On Wayland the bounds are relative to the parent window. `MenuController::SetAnchorParametersForItem` hands the
  compositor `kAdjustmentFlipY | kAdjustmentRezizeY`, so the compositor flips them above.
- On Mac `CalculateMenuBounds` flips them above the anchor when the space below is short.

Verified live in the dev browser over CDP (window 1050x928):

- Editor at the bottom-right corner flipped above and clamped to the right edge.
- Downloads card stays above its footer button, and flips below near the top.

Not verified:

- Bookmark row menu: the dev profile has no bookmarks. It uses the same helper.
- A native menu on screen.
