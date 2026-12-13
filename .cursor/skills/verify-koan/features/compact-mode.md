# Compact mode

Compact mode hides the sidebar outside the window frame so web content fills the width, then slides the sidebar back out as a floating overlay card when the user hovers near that window edge.

## Sub-features

- `compact-toggle-button` hides or restores the docked sidebar when clicking the top sidebar toggle button.
- `compact-toggle-shortcut` toggles compact mode with `Ctrl+S` on Linux or `Cmd+S` on macOS.
- `compact-edge-peek` reveals the floating sidebar when the pointer moves to the active window edge (`x <= 4` on left, `x >= width - 4` on right).
- `compact-peek-dismiss` slides the floating card back out when the pointer leaves into the page area.

## How to get to it (user POV)

- Click the sidebar toggle button in the sidebar header (`Hide sidebar` when expanded, `Show sidebar` when hidden).
- Press `Ctrl+S` on Linux or `Cmd+S` on macOS while focus is outside a page that consumes the shortcut.
- Run `Toggle sidebar` in the URL bar command list.
- Move the pointer against the outer edge of the window while compact mode is active to peek at tabs and controls.

## Driving it with control-koan

Preconditions:

- Koan is healthy via `control-koan.mjs doctor` with the sidebar expanded and no open popovers.

- **Hide sidebar.** Click the header toggle with `control-koan.mjs click --label "Hide sidebar"`. Wait 450 ms for the slide transition, then check `eval` on `document.querySelector('webui-browser-app').hasAttribute('compact')` and capture `aria`. Attribute `compact` is `true`, button accessible name becomes `Show sidebar`, and `#main` occupies full window width.
- **Trigger edge hover peek.** For a left sidebar, run `control-koan.mjs move --x 2 --y 300`; for a right sidebar, move to `--x 1278 --y 300`. Wait 250 ms. Attribute `peek` becomes `true`, `#sidebar` translates into view with drop shadow, and capture `<evidenceDir>/compact-peek.png`.
- **Dismiss peek on leave.** Move the pointer onto `#main`'s outer gutter outside the peeking card, for example `control-koan.mjs move --x 350 --y 4`, and wait 500 ms. Attribute `peek` clears and the floating sidebar slides back off-screen.
- **Restore docked sidebar.** Move back to the edge to show `Show sidebar`, click `Show sidebar`, or press `Ctrl+S` on Linux with `control-koan.mjs key --key s --modifiers ctrl`. Attribute `compact` clears and the toggle button label returns to `Hide sidebar`.

## Gotchas

- Clickable buttons inside the peeking card are unavailable while `peek` is false because the sidebar rests off-screen with pointer events disabled.
- Focusing the URL bar, opening a popover menu, or dragging the resize separator intentionally holds `peek` open even after the pointer leaves the sidebar.
- Wait at least 400 ms after clicking `Hide sidebar` before triggering edge hover so the exit slide animation finishes first.
- Over Chrome DevTools Protocol, moving directly onto coordinates inside the embedded page (`SurfaceEmbed`) does not always synthesize a DOM `mouseleave` on `#hotZone`. Move into the 6 px `#main` margin around the page card (such as `--x 350 --y 4`) so the shell receives the leave event reliably.
