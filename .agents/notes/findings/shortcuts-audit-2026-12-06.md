---
name: shortcuts-audit-2026-12-06
description: Regression audit of rethink/v1's keyboard shortcuts (Linux, CDP keys with native key codes, page focus and URL-bar focus); all Koan keys work, Ctrl+K/Ctrl+E/F6 from the page do nothing (Webium stubs)
---

# Shortcuts regression audit (2026-12-06)

Run on `rethink/v1` at `13a268a5` (binary built 18:33, shell rebuilt from HEAD), Linux Wayland, own profile. Table of
keys: `src/browser/koan_accelerators.cc` plus Chromium's `accelerator_table.cc`; see [shortcuts](../features/shortcuts.md).

## Method

`Input.dispatchKeyEvent` (`rawKeyDown` then `keyUp`) with `windowsVirtualKeyCode`, **`nativeVirtualKeyCode`** (same
value) and the DOM `code` (`KeyS`, `Digit1`, `Tab`, `PageDown`, `Equal`, `F11` …). Without `nativeVirtualKeyCode` the
core's accelerators never fire (Ctrl+Tab did nothing from page or shell; with it, it switches tabs): that is why
earlier "Ctrl+Tab does nothing" reports were harness artefacts. Page focus: a CDP click on the page area through the
shell target, then keys to the page target. Shell focus: a CDP click on the URL bar (focus `address>input>input`),
keys to the shell target. State read over CDP: the shell's tab rows (active, pinned), `compact`/`bookmarks`
attributes, content region `split`/`stacked`, `zoomPercent_`, `fullscreen-mode`, `#addressBox:popover-open`,
`copiedShown_`, shell focus path, target list (windows, DevTools, chrome:// tabs), page `location`/marker/focus.
Script: not committed (scratch `.tmp/keys-audit/audit.mjs`).

## Result

| Key | Expected | Page focus | URL bar focus |
| --- | --- | --- | --- |
| Ctrl+S | compact mode toggles | OK (page sees key first) | OK |
| Ctrl+Shift+C | copy URL, "Copied" | OK | OK |
| Ctrl+Shift+L | DevTools inspect, no compact | OK | OK |
| Ctrl+Shift+D | pin / unpin | OK | OK |
| Ctrl+Shift+B | bookmarks panel (focus to its search) | OK | OK |
| Ctrl+Alt+V / H / U | split side / stacked / unsplit | OK | OK |
| Ctrl+T | floating URL bar, page never sees key | OK | OK |
| Ctrl+N | new window | OK | OK |
| Ctrl+Shift+N | Incognito window | OK | OK |
| Ctrl+W, Ctrl+F4 | close tab | OK | OK |
| Ctrl+Shift+T | reopen closed tab | OK | OK |
| Ctrl+Tab / Ctrl+PgDn | next tab (wraps) | OK | OK |
| Ctrl+Shift+Tab / Ctrl+PgUp | previous tab | OK | OK |
| Ctrl+1, Ctrl+2, Ctrl+9 | tab 1, 2, last | OK | OK |
| Ctrl+Shift+PgDn / PgUp | move tab | OK (PgDn on last tab: no-op, correct) | OK |
| Ctrl+L, Alt+D | focus URL bar | OK | OK (already there) |
| **Ctrl+K, Ctrl+E** | focus URL bar for search | **nothing** (fixed the same day: floats the URL bar, checked) | n/a (already there) |
| **F6** | next pane (Chrome: URL bar from page) | **nothing** | n/a |
| Ctrl+H / Ctrl+J / Ctrl+Shift+O | history / downloads / bookmark manager tab | OK | OK |
| Ctrl+Shift+Delete | clear browsing data | OK | OK |
| Ctrl+U | view-source tab | OK | OK |
| Ctrl+D | bookmark editor | OK | OK |
| Ctrl+F | find bar | likely (focus leaves shell; bar is native, invisible to CDP) | likely (same) |
| Ctrl+R, F5, Ctrl+Shift+R | reload | OK | OK |
| Ctrl+= / Ctrl+- / Ctrl+0 | zoom 110 / 90 / 100 | OK | OK |
| F11 | browser fullscreen | OK | OK |
| F12, Ctrl+Shift+I, Ctrl+Shift+J | DevTools | OK | OK |
| Alt+Left | back | OK | OK |
| Ctrl+Shift+A | tab search | no target seen (unverified, may be a bubble CDP can't see) | same |

**Broken: Ctrl+K and Ctrl+E (`IDC_FOCUS_SEARCH`)**: `WebUIStubLocationBar::FocusSearch()` is `NOTIMPLEMENTED()`, so
from the page nothing happens. **F6 (`IDC_FOCUS_NEXT_PANE`)** does nothing from the page either; the comment in
`WebUIStubLocationBar::FocusLocation()` ("Ctrl+L (and Alt+D, F6)") is wrong about F6, which goes through pane
rotation, not `FocusLocation`. Neither is a key-mapping slip: the fix is a hook in the Webium stub (patch + build), so
left for the owner. Cheapest fix: `FocusSearch()` calls `window_->SetFocusToLocationBar(true)` like `FocusLocation()`
(Chrome also types "?" for search mode; Koan's URL bar has no such mode).

Not tested: Ctrl+O, Ctrl+P, Ctrl+Alt+Shift+S (native dialogs on the desktop), Alt+F / Alt+E / F10 (native app
menu), F7 (caret dialog), Esc stop-loading, Ctrl+G / F3 (needs find text), Alt+Right, Alt+Home, Ctrl+Q, macOS.
