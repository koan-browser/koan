---
name: agent-background-screenshots-2026-12-06
description: Measured how an agent screenshots its background tab in Koan (Webium, SurfaceEmbed) on Linux: works in a shown window, hangs when minimized, fixed by a hidden capturer on the shell
---

# Agent screenshots of a background tab (2026-12-06)

Owner's ask: an agent gets a screenshot of its tab without bringing the tab or the window to the front. Measured on
`out/Koan` (M159, Webium shell, SurfaceEmbed tabs), Linux Wayland, DPR 1.667, with raw CDP and with OpenCode Browse
0.3.1 (`browse screenshot`, extension `chrome.debugger`). The agent's tab is never activated; the user's tab stays
the active one throughout.

## What upstream already does

- `PageHandler::CaptureScreenshot` (`content/browser/devtools/protocol/page_handler.cc`) takes
  `IncrementCapturerCount(stay_hidden=true, stay_awake=true)` for each screenshot, so a hidden tab produces a frame
  while its page stays `hidden`.
- `SurfaceEmbedConnectorImpl::UpdateKeepSurfaceAlive` keeps a captured child's surface alive on the root compositor,
  so viz aggregates it for the copy even though the shell doesn't paint the tab
  (`chrome/browser/surface_embed_background_tab_capture_interactive_uitest.cc` covers tab capture).
- `DesktopWindowTreeHostPlatform` hides the compositor when the window is minimized unless a `VideoCaptureLock` is
  held; `WebContentsViewAura::OnCapturerCountChanged` takes one for captured contents in that window. A SurfaceEmbed
  tab's view isn't in the window, so capturing the tab takes no lock.

## Measured

| Case | Result |
| --- | --- |
| Background tab, window shown, raw CDP `Page.captureScreenshot` | works, 0.47-1.3 s, page `visibilityState` stays `hidden` |
| Background tab, window shown, `browse screenshot` | works, 0.3-0.9 s (5 runs) |
| Background tab, window **minimized**, raw CDP | **never returns** (8 s timeout) |
| Active tab, window minimized, raw CDP | never returns either |
| Background tab, window minimized, `browse screenshot`, before the fix | never returns (40 s timeout) |
| Same, raw CDP, with a capture of the shell contents running at the same time | works, 0.8-3.4 s, fresh frame |
| Background tab, window minimized, `browse screenshot`, with the fix | works, 0.9 s (5 runs; first after minimizing 4.5 s); window stays minimized |

The fix: while an agent drives a tab in a window, `ShellEventsHandler` holds
`IncrementCapturerCount(stay_hidden=true, stay_awake=false)` on the window's shell contents; that is captured contents
in the window, so `WebContentsViewAura` takes the `VideoCaptureLock` and the compositor stays visible when minimized.
Freshness was checked with a marker written into the page just before each shot.

## Not measured

- Window covered by another app or unfocused: not separately driven (no desktop input). Wayland reports no
  occlusion to Chromium, so a covered window keeps its compositor; the minimized case is the stricter one.
- macOS: occlusion hides windows there; `WebContentsViewMac` takes the same kind of lock through its views host.
  Unbuilt until the Mac build of the new base.
- browse's DPR normalisation: browse asks for CSS-pixel images (775-790 px wide here); whether that goes through
  device emulation and re-lays out the hidden page (the old build's reason for `Koan.captureScaled`) is unchecked.
