# Ctrl+T opens the URL bar without creating a tab

> Date: 2026-10-21 · Status: accepted · Decided by: agent (reviewed)

Ctrl+T is a Koan accelerator that opens the URL bar for a new tab; the new-tab button's `kActionNewTab` callback is swapped per window to do the same. While the bar is open for a new tab, `ChromeOmniboxClient::OnAutocompleteAccept` turns CURRENT_TAB into NEW_FOREGROUND_TAB, so the tab is created only when the user picks something.

Why: as in Zen, an empty tab never appears. There is no hook in `chrome::NewTab()`, because its callers (for example `CreateNewTabGroup`) use the tab it returns.

Consequence / code: `patches/chrome/browser/ui/omnibox/chrome_omnibox_client.cc.patch`, `src/browser/ui/views/koan_url_bar_controller.cc`. Related: https://github.com/koan-browser/koan/issues/36, https://github.com/koan-browser/koan/pull/58, [url-bar](../features/url-bar.md).
