# Koan is a Chromium fork with a native C++ Views UI

> Date: 2026-10-18 · Status: accepted · Decided by: maintainer

Koan is built as a fork of Chromium with its browser UI in native C++ Views, not on Electron or CEF. Rarely used screens (settings, editors) may be Lit WebUI, never React.

Why: Electron lacks full extension support, `chrome://` pages, profiles and sync, and the owner wants maximum UI performance.

Consequence / code: Koan code lives in `src/` (GN `//koan`), views in `src/browser/ui/views/`, WebUI pages in `src/browser/ui/webui/`. Reaffirmed by [Keep the native Views architecture](2026-11-02-keep-native-views-architecture.md).
