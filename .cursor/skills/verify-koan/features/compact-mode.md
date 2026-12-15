# Compact mode

Compact mode hides the sidebar outside the window frame so web content fills the width, then slides the sidebar back out as a floating overlay card when the user hovers near that window edge.

## Sub-features

- `compact-toggle-button` hides or restores the docked sidebar when clicking the top sidebar toggle button.
- `compact-toggle-shortcut` toggles compact mode with `Ctrl+S` on Linux or `Cmd+S` on macOS.
- `compact-edge-peek` reveals the floating sidebar when the pointer enters `#hotZone` along the active window edge (`10 px` wide when windowed, `6 px` when maximized or in browser fullscreen, and hidden in tab fullscreen).
- `compact-peek-dismiss` slides the floating card back out when the pointer leaves into the page area.

## How to get to it (user POV)

- Click the sidebar toggle button in the sidebar header (`Hide sidebar` when expanded, `Show sidebar` when hidden).
- Press `Ctrl+S` on Linux or `Cmd+S` on macOS while focus is outside a page that consumes the shortcut.
- Run `>Toggle sidebar` in the URL bar command list, or choose the sidebar collapse toggle in the macOS `View` menu.
- Move the pointer against the outer edge of the window while compact mode is active to peek at tabs and controls.

## Driving it with control-koan

Preconditions:

- Koan is healthy via `control-koan.mjs doctor` with the sidebar expanded (`compact` false — note compact state persists per window across sessions) and no open popovers.

- **Hide sidebar.** Click the header toggle with `control-koan.mjs click --label "Hide sidebar"`. Wait with `control-koan.mjs wait --ms 350` for the 280 ms slide transition, then check `eval` on `document.querySelector('webui-browser-app').hasAttribute('compact')` and capture `aria`. Attribute `compact` is `true`, button accessible name becomes `Show sidebar`, and `#main` occupies full window width.
- **Trigger edge hover peek.** For a left sidebar, run `control-koan.mjs move --x 2 --y 300`; for a right sidebar, move to `--x <winW - 2> --y 300` (inside the `10 px` windowed or `6 px` maximized/browser-fullscreen `#hotZone`). Run `control-koan.mjs wait --ms 320` so the 280 ms slide-in settles. Attribute `peek` becomes `true`, `#sidebar` translates into view with drop shadow, and capture `<evidenceDir>/compact-peek.png`.
- **Dismiss peek on leave.** Move the pointer onto `#main`'s outer gutter outside the peeking card, for example `control-koan.mjs move --x 350 --y 4` (or `y = winH - 3` on macOS right-sidebar to clear `#topHotZone`), and run `control-koan.mjs wait --ms 650` (attribute clears after ~350 ms; 280 ms slide-out finishes by ~630 ms). Attribute `peek` clears and the floating sidebar slides back off-screen.
- **Restore docked sidebar.** Move back to the edge (`control-koan.mjs move --x 2 --y 300`), wait with `control-koan.mjs wait --ms 320` for `Show sidebar` to settle inside the viewport (clicking `Show sidebar` while `peek` is false is rejected by `control-koan.mjs`'s viewport guard), then click `Show sidebar`, or press `Ctrl+S` on Linux (`--modifiers ctrl`) / `Cmd+S` on macOS (`--modifiers cmd`) with `control-koan.mjs key --target page --key s --modifiers ctrl`. Attribute `compact` clears and the toggle button label returns to `Hide sidebar`.

## Gotchas

- Clickable buttons inside the peeking card are unavailable while `peek` is false because the sidebar rests off-screen with pointer events disabled.
- Focusing the URL bar or bookmarks panel, opening a popover menu or SSH modal dialog, dragging a tab, or dragging the resize separator intentionally holds `peek` open even after the pointer leaves the sidebar.
- The compact exit slide runs for `280 ms` (`--koan-dur-slow`); hovering `#hotZone` mid-exit triggers a smooth `[peek-handoff]`, so wait `>= 350 ms` after clicking `Hide sidebar` when verifying the settled hidden state before hovering.
- Over Chrome DevTools Protocol, moving directly onto coordinates inside the embedded page (`SurfaceEmbed`) does not always synthesize a DOM `mouseleave` on `#hotZone`. Move into the 6 px `#main` margin around the page card (such as `--x 350 --y 4`) so the shell receives the leave event reliably.
