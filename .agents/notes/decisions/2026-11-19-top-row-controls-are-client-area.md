# Controls in the sidebar's top row are client area

> Date: 2026-11-19 · Status: accepted · Decided by: maintainer

Koan's views in the vertical strip's top row go through `koan::IsSidebarClientArea`; the empty part of the row still drags and zooms the window. New controls near the window top need a hit-test browser test and a real-click Mac step.

Why: otherwise the Mac turns a press on back, forward or reload into a window drag. UI DevTools clicks skip this hit test, so e2e alone can't catch it.

Consequence / code: `patches/chrome/browser/ui/views/frame/vertical_tab_strip_region_view.cc.patch`, `src/browser/ui/views/koan_sidebar_tabs.cc`. Related: https://github.com/koan-browser/koan/pull/400, [sidebar-tabs](../features/sidebar-tabs.md), [window-chrome](../features/window-chrome.md).
