---
name: shell-buttons-2026-12-05
description: Every button in the Webium shell clicked on native Linux/Wayland, what worked, what was fixed, what is still upstream's stub
---

# Shell buttons, checked one by one (2026-12-05)

Native Linux, Wayland (GNOME), clean M159 base. Clicked with CDP `Input.dispatchMouseEvent` on the `browser_ui`
target; effects read back over CDP (window state, URLs), native menus and bubbles read through AT-SPI.

| Control | Result |
| --- | --- |
| Toggle sidebar (compact) | Works; edge hover peeks the sidebar, the button there turns compact off. Was shell-only with no key; fixed 2026-12-06: the core owns it (upstream's per-window vertical tab strip collapse state), Ctrl+Shift+L toggles it, it survives reload and restart ([compact-mode](../features/compact-mode.md)) |
| Back, forward, reload | Work. Right-click on back shows the history menu |
| Minimize | Works |
| Maximize | Was maximize-only: a second click did nothing and the icon never changed. Fixed: the core sends `koan-window-state` {maximized} (`koan_shell_events.cc`, a `WidgetObserver`), the button restores and shows the restore icon; the state comes back after a shell reload |
| Close | Works (closes the window; with the session fix, tabs come back) |
| Site information (pill icon) | Opens Chromium's page info bubble. Whether Escape or a click outside closes it was not confirmed (CDP clicks are not native clicks) |
| Bookmarks | Opens and closes the side panel, but the panel is upstream Webium's unstyled dev stub (`+URL`, `+Folder`, `Edit`, `Move`, `Delete` buttons) |
| Profile | Opens Chromium's profile bubble |
| App menu (⋮) | Opens Chromium's app menu with every item |
| Tab: click, close, right-click | Work. The tab menu had upstream's "Show tabs vertically" and said "to the right"; fixed 2026-12-06: no switch, "below" ([sidebar-tabs](../features/sidebar-tabs.md)) |
| + New Tab | Opens the floating URL bar |

Accessibility: back, forward, the three window buttons, site information, bookmarks, profile and every tab's close
button had no accessible name (screen readers and AT-SPI saw an empty button). They now have titles. The strings are
English literals in the shell for now; Webium's own strings come from `kStrings` in `webui_browser_ui.cc`, and
localising Koan's means adding them there.

Ways to test that work here: CDP on port 9222 for the shell and pages; AT-SPI (cua-driver `get_window_state`) to see
native menus and bubbles. Native input does not work on Wayland from cua-driver (its X11 path fails), and a desktop
key goes to whichever app has focus, not necessarily Koan.

## Follow-up, 2026-12-06: daily-driver gaps

Reachability: History, Downloads, Extensions and Settings are in the app menu (⋮) and in the URL bar's commands
(`>` then the name); each command opens its page in a tab the shell shows. Keys: see
[shortcuts](../features/shortcuts.md) (New shell). Fixed: compact mode state and key, the tab menu, the app menu's
More tools switch, the find bar's place (it covered the sidebar's tabs).

Still open after the first follow-up; second follow-up, 2026-12-06 (fixed unless noted):

- Zoom indicator: fixed, a zoom chip in the URL pill fed by upstream's `BrowserWindowZoomObserver`; Chrome's zoom
  bubble still doesn't show ([url-bar](../features/url-bar.md)).
- Print preview's place: fixed, tab-modal dialogs hang from the page card's top
  ([window-chrome](../features/window-chrome.md)).
- F11: fixed, window buttons hide and the sidebar peeks from the edge; the Esc notice's widget is gone after leaving
  fullscreen, so the screenshot was stale ([window-chrome](../features/window-chrome.md)).
- Incognito marker: fixed, an "Incognito" chip in place of the profile button
  ([window-chrome](../features/window-chrome.md)).
- Pages couldn't claim browser keys: fixed, page first for non-reserved keys ([shortcuts](../features/shortcuts.md)).
- Ctrl+Shift+C confirmation: fixed, "Copied" over the page ([shortcuts](../features/shortcuts.md)).
- URL pill empty after a shell reload: fixed ([url-bar](../features/url-bar.md)).
- Settings > Appearance > "Tab strip position": hidden (dd56fd2).
- Verified only on Linux; macOS's Cmd+Shift+L path (`accelerators_cocoa.mm`) is unbuilt here.

Testing note: CDP `Input.dispatchKeyEvent` reaches browser accelerators only with `nativeVirtualKeyCode` set (else
DevTools marks the event `skip_if_unhandled`). Scripts in `.tmp/daily/` (scratch, not committed).
