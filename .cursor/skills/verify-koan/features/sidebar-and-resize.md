# Sidebar position and resizing

Users can drag or keyboard-adjust the sidebar width between 212 px and 480 px, double-click the divider to restore the responsive default width, and place the sidebar on either the left or right side of the window.

## Sub-features

- `sidebar-drag-resize` widens and narrows the sidebar continuously along its page-facing separator handle.
- `sidebar-bounds` clamps width to at least 212 px and at most 480 px, shrinking the max bound on narrow viewports so content keeps 320 px.
- `sidebar-reset` restores the responsive default width when the user double-clicks the separator handle.
- `sidebar-keyboard-resize` adjusts width with ArrowLeft, ArrowRight, Home, and End when the separator has focus.
- `sidebar-position-setting` switches the sidebar between left and right from `chrome://settings/appearance`.
- `sidebar-position-command` toggles sidebar side from the URL bar command list.

## How to get to it (user POV)

- Drag the vertical separator handle along the inner edge of the sidebar (`Resize sidebar`).
- Double-click the separator handle to reset width back to default.
- Focus the separator handle and press `ArrowLeft`, `ArrowRight`, `Home`, or `End`.
- Open `chrome://settings/appearance` and change `Sidebar position` between `Left` and `Right`.
- Focus the URL bar, enter commands mode with `>Move sidebar to other side` (or `>right sidebar`), and press `Enter` (outside `>` mode, arrow down to or click the command row).
- On macOS with the sidebar on the right, traffic lights stay hidden at rest; move the pointer to the top edge (`#topHotZone`) to slide down the 34 px `#topLightsBar` (`[top-lights]`).

## Driving it with control-koan

Preconditions:

- Koan is healthy via `control-koan.mjs doctor` at 1280x800 with the sidebar expanded.
- Testing `sidebar-position-setting`, `sidebar-position-command`, and persisted custom widths end to end requires a Koan binary built with `koan.sidebar.on_right`, `koan.sidebar.width` (`koanSidebarLayoutCore`), the `settingsPrivate` allowlist (`prefs_util.cc.patch`), and the Settings `appearance_page` patch.

- **Capture baseline bounds.** Run `control-koan.mjs aria --out <evidenceDir>/sidebar-baseline.aria.txt`, `control-koan.mjs screenshot --out <evidenceDir>/sidebar-baseline.png`, and read initial `#sidebar` bounds via `eval`. The separator `Resize sidebar` reports `role="separator"`, `valuemin=212`, `valuemax=480`.
- **Drag wider.** Run `control-koan.mjs drag --label "Resize sidebar" --dx 100 --dy 0` and capture `<evidenceDir>/sidebar-widened.png`. Sidebar width grows by roughly 100 px (for example 248 px becomes 348 px).
- **Verify minimum clamp.** Run `control-koan.mjs drag --label "Resize sidebar" --dx -400 --dy 0`. Sidebar width stops at `212`.
- **Verify maximum clamp.** Run `control-koan.mjs drag --label "Resize sidebar" --dx 500 --dy 0`. Sidebar width stops at `480`.
- **Double-click reset.** Run `control-koan.mjs dblclick --label "Resize sidebar"`. Sidebar returns to its responsive default width around `248` px at 1280 px viewport width.
- **Keyboard resize.** Run `control-koan.mjs focus --label "Resize sidebar"`, then `control-koan.mjs key --key ArrowRight` (steps by `16` px, e.g. `248` to `264`), `control-koan.mjs key --key Home`, and `control-koan.mjs key --key End`, followed by `dblclick`. `Home` sets width to `212`, `End` sets width to `480`, and `dblclick` restores default.
- **Verify Settings position control.** Run `control-koan.mjs open --url "chrome://settings/appearance"`, then target `settings` to locate `#koanSidebarPosition`, focus its `<select>` (`control-koan.mjs focus --target settings --selector "select[aria-label='Sidebar position']"`), switch to `Right` (`ArrowDown`), and return to `shell`. `webui-browser-app` acquires attribute `sidebar-right`, `#sidebar` sits flush against the window right edge, `#navButtons` sits left of `#compactButton`, and `#compactButton` shows icon `webui-browser:sidebar-right`.
- **Reset to left.** Change `#koanSidebarPosition` back to `Left` (`ArrowUp`) or run `>right sidebar` + `Enter` (commands mode) in the URL bar. Attribute `sidebar-right` clears.
- **Verify maximized and fullscreen modes.** Launch with `--width 1280 --height 800 --screen-width 1920 --screen-height 1080`, click `Maximize` on Linux (or run `control-koan.mjs window-state --set maximized` if needed; on macOS over SSH run `control-koan.mjs --cdp-port 9445 window-state --set maximized` for zoomed mode and run compiled `axprobe press-green <pid>` or `swift .cursor/skills/verify-koan/scripts/mac-ax-probe.swift press-green <pid>` followed by `inspect <pid>` verifying `"fullscreen": true` from `AXFullScreen` for real macOS native fullscreen Space, because CDP `window-state --set fullscreen` may not move an unfocused macOS window into a fullscreen Space), then check:
  - `webui-browser-app` gains `maximized` (and on Linux `#maximizeButton` shows `Restore`; macOS has no HTML caption buttons), `#hotZone` width shrinks to `6px` (`--koan-gutter`) when `[compact][maximized]` or `[compact][fullscreen-mode='browser']`, and macOS right-side `#topHotZone` shrinks from `8px` to `6px` under `[sidebar-right][traffic-lights][maximized]:not([fullscreen-mode='tab'])`.
  - Dragging down to `212px` keeps `#sidebarHeader` buttons (`#compactButton`, `#navButtons`, and Linux `.captionButtonsDiv` / `#closeButton`) inside `#sidebar` bounds without clipping or horizontal overflow.
  - Compact peek and resize drag/keyboard behave cleanly while maximized and in fullscreen. On macOS right-sidebar, `#topLightsBar` hover/non-overlap applies while windowed or maximized (in native fullscreen `trafficLights_` is `false` and `#topHotZone`/`#topLightsBar` are hidden because AppKit manages fullscreen titlebar lights). Use `click --label "Restore"` on Linux (or `window-state --set normal`, `F11` / `Ctrl+Cmd+F`, or URL bar `>Full screen` to exit fullscreen) to restore normal bounds.

## Gotchas

- An unpatched older release binary running with `--shell-source` does not register `koan.sidebar.on_right` or expose `#koanSidebarPosition` in `chrome://settings/appearance`. When testing `sidebar-position-setting` against such a binary, report the missing control as an unmet core precondition.
- During drag tests on a narrower window under 800 px wide, the upper bound caps below 480 px (`viewportWidth - 320`) so the page card stays usable; below `532 px` viewport width, `End` collapses to `212 px` because `maxSidebarWidthForViewport` floors at `212`.
- Keyboard `ArrowLeft` widens a right-side sidebar and narrows a left-side sidebar. Check sidebar direction before asserting step sign.
- On macOS with a right-side sidebar, moving pointer to top gutter `--y 4` triggers `#topHotZone` (`[top-lights]`). To test dismissing `[top-lights]` or `peek` over CDP without hitting `SurfaceEmbed` or `#topHotZone`, move into `#main`'s bottom gutter (`y = winH - 3`).
