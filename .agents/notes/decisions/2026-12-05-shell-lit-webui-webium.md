# The shell is a Lit WebUI over a thin C++ core, modelled on Chromium's Webium

> Date: 2026-12-05 · Status: accepted direction, spike first · Decided by: owner

Koan's shell (sidebar, tabs, Spaces, URL bar dropdown, palette, Glance and split chrome, compact mode, settings,
welcome, library, agent indicator) becomes one Lit/TypeScript WebUI document per window, drawing the whole window's
chrome, with tab content embedded through `components/surface_embed`, after Chromium's experimental Webium
(`kWebium`, `chrome/browser/ui/webui_browser/`, `components/browser_apis/`). A thin C++ core owns state on Chromium's
models, native-only pieces (window frame, traffic lights, vibrancy, trackpad swipes, haptics, native menus and
prompts) and agent control, and exposes a Koan-owned Mojo API to the shell. Lit, not React.

Why: the current shell is ~88k lines of C++ Views behind CI-only builds, so every UI change waits ~44 min or more.
With the shell in TS, layout is CSS and a change reloads in seconds against a prebuilt core; only API changes need a
build. Chromium is building the same split for the same reason. Lean web components (Edge WebUI 2.0) are fast;
heavy React shells (Vivaldi, early Edge) are where web shells got slow.

Consequence: a one-build spike on the Chromium base first (Webium on, a dev switch that loads the shell from a folder or
localhost), measuring startup, memory, idle CPU, input latency in the shell and in tabs, tab drag, 1000 tabs and an
overlay over a tab. If the numbers are bad, fall back to a native frame with WebUI panels. Webium is reference code,
not a dependency: Koan owns its API. The dev switch ships in every build ([decision](2026-12-05-shell-dev-switch-every-build.md)).
Research: [shell-architecture](../research/shell-architecture.md). Instructions: `shell/AGENTS.md`.
