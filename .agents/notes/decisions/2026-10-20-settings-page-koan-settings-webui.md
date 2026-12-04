# Koan's settings are a separate chrome://koan-settings page driven by a C++ table

> Date: 2026-10-20 · Status: superseded by [Koan's settings live inside chrome://settings](2026-11-11-settings-inside-chrome-settings.md) · Decided by: agent (reviewed)

Koan's settings are their own plain WebUI page, chrome://koan-settings, not a section of chrome://settings. Its HTML, CSS and JS are embedded into the binary by a GN action and served through `WebUIDataSource::SetRequestFilter`, so no grit target, resource id or `.pak` list changes upstream; one hook patch registers the `WebUIConfig`. What the page shows comes from one table (panes > groups > rows bound to profile prefs), and the handler writes only prefs listed there. Features apply changes live by observing their prefs. The shortcut editor suspends the window's FocusManager shortcuts while recording a key.

Why: a section in chrome://settings would mean patching its Polymer/TS build.

Consequence / code: the row table `src/browser/ui/webui/koan_settings_rows.cc` and live-applied prefs survive; the separate page was replaced on 2026-11-11. Related: https://github.com/koan-browser/koan/issues/39, https://github.com/koan-browser/koan/pull/46, [settings](../features/settings.md).
