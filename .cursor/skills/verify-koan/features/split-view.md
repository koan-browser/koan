# Split view

Users can pair two tabs inside `#contentRegion` side by side or stacked top-and-bottom, drag or keyboard-adjust the divider ratio between `10%` and `90%`, double-click to reset to 50/50, and exit split view without closing either tab.

## Sub-features

- `split-side-by-side` pairs the active tab with the next unsplit tab (or second selected tab) side by side inside `#contentRegion` with a vertical `Resize split view` divider.
- `split-stacked` switches the active split (or creates a new split) to top-and-bottom stacked panes with a horizontal `Resize split view` divider.
- `split-resize` drags or keyboard-adjusts `#divider` between `10%` and `90%` (`5%` steps, `Home`/`End`, double-click resets to `50%`).
- `split-unsplit` exits split view back to regular tabs without closing either tab.

## How to get to it (user POV)

- Press `Ctrl+Alt+V` (Linux) / `Cmd+Shift+\` (macOS) or run `>Split view with next tab` in the URL bar to split side by side.
- Press `Ctrl+Alt+H` (Linux) / `Cmd+Shift+-` (macOS) or run `>Split view, stacked` to switch to stacked layout.
- Drag the divider between panes, focus it and press `ArrowLeft`/`ArrowRight` (or `ArrowUp`/`ArrowDown` when stacked), `Home`, or `End`, or double-click the divider to reset to 50/50.
- Press `Ctrl+Alt+U` (Linux) / `Ctrl+Shift+-` (macOS) or run `>Unsplit` to leave split view.

## Driving it with control-koan

Preconditions:

- Koan is healthy via `control-koan.mjs doctor` with at least two unsplit tabs open (for example run `control-koan.mjs open --url "data:text/html,%3Ctitle%3ESplit%20Partner%3C/title%3E%3Ch1%3EPartner%3C/h1%3E"`).

- **Enter side-by-side split.** Run `control-koan.mjs key --target page --key v --modifiers ctrl,alt` and `control-koan.mjs wait --ms 350`. Check `eval` on `#contentRegion`: `split` attribute is `true`, `stacked` is `false`, and divider `Resize split view` exposes `role="separator"`, `aria-orientation="vertical"`, `aria-valuemin="10"`, `aria-valuemax="90"`, and `aria-valuenow="50"`. Capture `control-koan.mjs screenshot --out <evidenceDir>/split-side-by-side.png` and `control-koan.mjs aria --out <evidenceDir>/split-side-by-side.aria.txt`.
- **Drag and reset divider.** Run `control-koan.mjs drag --label "Resize split view" --dx 120 --dy 0`, verify `aria-valuenow` increases (e.g. `50` to `62`), then run `control-koan.mjs dblclick --label "Resize split view"` to confirm `aria-valuenow` returns to `50`.
- **Keyboard resize.** Run `control-koan.mjs focus --label "Resize split view"`, then `control-koan.mjs key --key ArrowRight` (`55`), `control-koan.mjs key --key Home` (`10`), `control-koan.mjs key --key End` (`90`), and `control-koan.mjs dblclick --label "Resize split view"` (`50`).
- **Switch to stacked layout.** Run `control-koan.mjs key --target page --key h --modifiers ctrl,alt` and `control-koan.mjs wait --ms 300`. Verify `#contentRegion` has `[split][stacked]` and `aria-orientation="horizontal"`, and capture `control-koan.mjs screenshot --out <evidenceDir>/split-stacked.png`.
- **Unsplit and clean up partner tab.** Run `control-koan.mjs key --target page --key u --modifiers ctrl,alt` and `control-koan.mjs wait --ms 300` (`split` clears), then run `control-koan.mjs click --label "Split Partner" --button middle` to close the extra tab.

## Gotchas

- Splitting requires at least two unsplit tabs with matching pinned state; otherwise `SplitActiveTab` is a no-op.
- On macOS, synthetic CDP `Input.dispatchKeyEvent` events lack a native `NSEvent` and do not fire `WebUIBrowserWindow::HandleKeyboardEvent`; drive split commands on macOS via the URL bar (`>Split view with next tab`, `>Split view, stacked`, `>Unsplit`) or `scripts/e2e/split_visibility.mjs`.
- To verify that switching focus between split panes keeps the unfocused pane `visibilityState === "visible"` and ticking `requestAnimationFrame` frames, run `scripts/e2e/split_visibility.mjs` against a binary built with the split-visibility C++ fix.
