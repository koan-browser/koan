# Keep the native Views architecture

> Date: 2026-11-02 · Status: accepted · Decided by: maintainer

After the owner asked "Did we engineer this correctly?", a review kept the architecture: C++ Views for anything always visible, animated, or used per click or keystroke; WebUI only for occasional, form- or list-heavy pages such as settings. Customisation comes through design tokens and themes, not CSS. State stays in Chromium's own systems (prefs, tab strip and groups, session restore, ThemeService), with no parallel store.

Why: Chrome's own Mac UI is Views, so Views is first-class on macOS; hot-path UI in Views costs no renderer process and no idle repaints. Vivaldi's React UI and Edge's earlier React UI were slower; wrapping Chromium as an SDK in a Swift app (Arc, Dia) needs a dedicated team.

Consequence / code: `src/browser/ui/views/`, WebUI in `src/browser/ui/webui/`. Reaffirms [Chromium fork with native Views UI](2026-10-18-chromium-fork-native-views-ui.md). Details: [architecture review](../findings/architecture-review-2026-11-02.md). Related: https://github.com/koan-browser/koan/issues/48.
