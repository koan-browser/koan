# Build on Chromium's own vertical tabs and split view

> Date: 2026-10-18 · Status: accepted · Decided by: maintainer

Koan's sidebar sits on upstream's launched vertical tabs (`VerticalTabStripRegionView`) and its split view on upstream's `MultiContentsView`. Glance, workspaces (Spaces), Essentials and Linux compact mode are Koan-native, because upstream has no equivalent.

Why: reusing launched upstream features keeps the patch layer small and inherits Chromium's fixes, drag and drop, accessibility and session handling.

Consequence / code: `src/browser/ui/views/koan_sidebar_tabs.h`, upstream audit in `../upstream/vertical-tabs.md`. Related: [sidebar-tabs](../features/sidebar-tabs.md), [split-view](../features/split-view.md).
