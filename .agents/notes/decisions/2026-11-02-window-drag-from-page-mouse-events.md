# Window dragging from the page watches the page's mouse events, not a hit test

> Date: 2026-11-02 · Status: accepted · Decided by: agent (reviewed)

Koan adds a `RenderWidgetHost::AddMouseEventCallback` to the active tab's page. A press in the top 5% asks the page, in an isolated world, whether the point is empty space (Zen's ZenWindowDragChild checks); moving past a threshold swallows the rest of the gesture, releases the button for the page and starts the move (`Widget::RunMoveLoop` on macOS, `WmMoveResizeHandler` on Linux).

Why: nothing has to be decided synchronously in a hit test. Synthetic CDP mouse events go through the same callback, so e2e tests can check what the page sees without a window manager. The same callback tells the download animation where the page was clicked, since on macOS the page is a native view that Views' handlers never see.

Consequence / code: `src/browser/ui/views/koan_window_drag.cc`, `src/browser/ui/views/koan_zen_window_drag.cc`. Related: https://github.com/koan-browser/koan/issues/44, https://github.com/koan-browser/koan/pull/66, [window-chrome](../features/window-chrome.md).
