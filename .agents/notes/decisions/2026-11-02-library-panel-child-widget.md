# The Library is a child widget that slides over the page

> Date: 2026-11-02 · Status: accepted · Decided by: agent (reviewed)

Like Glance, the Library panel is a TYPE_CONTROL child widget, so it sits above the page's native window and gets the pointer; its view layer is translated for Zen's spring. It covers the page instead of sliding it aside. The widget is kept for 30 s after closing and does no work while closed. History, Downloads and Recently Closed come from Chromium's services (HistoryService, DownloadManager, TabRestoreService); Spaces is a thin view over the Spaces controller.

Why: Chromium draws the page in its own native window, which view transforms don't move, so Zen's "page slides aside" can't be done. Reusing Chromium's services avoids a parallel store. Zen also unmounts its sections after a delay.

Consequence / code: `src/browser/ui/views/koan_library_controller.cc`, `src/browser/koan_library_logic.cc`. Related: https://github.com/koan-browser/koan/issues/43, https://github.com/koan-browser/koan/pull/64, [library](../features/library.md).
