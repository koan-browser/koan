# Koan's settings live inside chrome://settings; chrome://koan-settings only redirects

> Date: 2026-11-11 · Status: accepted · Decided by: owner

Koan's panes (Look and Feel, Tabs, Shortcuts, Agents) are a `SettingsPlugin` section of chrome://settings, first in its menu, and the page opens on Look and Feel. One search box covers Koan's rows and Chromium's. chrome://koan-settings[/<pane>] redirects to chrome://settings/koan/<pane>, and the separate WebUI is removed.

Why: the owner wanted all settings in one page with one search. Framing chrome://settings is a dead end (`chrome.send` binds only for outermost main frames) and re-implementing Chromium's settings would change every milestone; Zen and Brave both extend the browser's own settings page.

Consequence / code: `src/browser/ui/webui/koan_settings_ui.cc` (`ExtendSettingsUI()`), `src/browser/ui/webui/koan_settings_rows.cc`, `patches/chrome/browser/ui/webui/settings/settings_ui.cc.patch`, audit `../upstream/settings.md`. Supersedes [the chrome://koan-settings page](2026-10-20-settings-page-koan-settings-webui.md). Related: https://github.com/koan-browser/koan/pull/297, [settings](../features/settings.md).
