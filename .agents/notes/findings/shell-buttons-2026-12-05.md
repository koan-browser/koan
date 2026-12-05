---
name: shell-buttons-2026-12-05
description: Every button in the Webium shell clicked on native Linux/Wayland, what worked, what was fixed, what is still upstream's stub
---

# Shell buttons, checked one by one (2026-12-05)

Native Linux, Wayland (GNOME), clean M159 base. Clicked with CDP `Input.dispatchMouseEvent` on the `browser_ui`
target; effects read back over CDP (window state, URLs), native menus and bubbles read through AT-SPI.

| Control | Result |
| --- | --- |
| Toggle sidebar (compact) | Works; edge hover peeks the sidebar, the button there turns compact off. No keyboard shortcut, and the state is shell-only (lost on reload or restart; TODO in `app.ts`) |
| Back, forward, reload | Work. Right-click on back shows the history menu |
| Minimize | Works |
| Maximize | Was maximize-only: a second click did nothing and the icon never changed. Fixed: the core sends `koan-window-state` {maximized} (`koan_shell_events.cc`, a `WidgetObserver`), the button restores and shows the restore icon; the state comes back after a shell reload |
| Close | Works (closes the window; with the session fix, tabs come back) |
| Site information (pill icon) | Opens Chromium's page info bubble. Whether Escape or a click outside closes it was not confirmed (CDP clicks are not native clicks) |
| Bookmarks | Opens and closes the side panel, but the panel is upstream Webium's unstyled dev stub (`+URL`, `+Folder`, `Edit`, `Move`, `Delete` buttons) |
| Profile | Opens Chromium's profile bubble |
| App menu (⋮) | Opens Chromium's app menu with every item |
| Tab: click, close, right-click | Work. The tab menu includes upstream's "Show tabs vertically", which means nothing in Koan |
| + New Tab | Opens the floating URL bar |

Accessibility: back, forward, the three window buttons, site information, bookmarks, profile and every tab's close
button had no accessible name (screen readers and AT-SPI saw an empty button). They now have titles. The strings are
English literals in the shell for now; Webium's own strings come from `kStrings` in `webui_browser_ui.cc`, and
localising Koan's means adding them there.

Ways to test that work here: CDP on port 9222 for the shell and pages; AT-SPI (cua-driver `get_window_state`) to see
native menus and bubbles. Native input does not work on Wayland from cua-driver (its X11 path fails), and a desktop
key goes to whichever app has focus, not necessarily Koan.
