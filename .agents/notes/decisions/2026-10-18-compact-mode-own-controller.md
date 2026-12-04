# Compact mode uses Koan's own controller, not ImmersiveModeController

> Date: 2026-10-18 · Status: accepted · Decided by: maintainer

Compact mode is a Koan controller. It reuses vertical tabs' expand-on-hover with a collapsed width of 0 for the sidebar, and a layer-transform slide for the toolbar.

Why: Chromium's `ImmersiveModeController` path is tied to fullscreen and to ChromeOS/macOS frame code.

Consequence / code: `src/browser/ui/views/koan_compact_mode_controller.cc`. Related: [compact-mode](../features/compact-mode.md).
