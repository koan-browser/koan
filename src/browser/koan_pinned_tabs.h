// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_PINNED_TABS_H_
#define KOAN_BROWSER_KOAN_PINNED_TABS_H_

class BrowserWindowInterface;
class GURL;

namespace tabs {
class TabInterface;
}

namespace koan {

// Pinned tabs are Chrome's pinned tabs (TabStripModel's pinned state, saved
// and restored by Chrome's session). Koan adds one thing to them: the pinned
// URL, the page the tab was pinned on. Closing a pinned tab (Ctrl+W, its close
// button) sends it back there and unloads it instead of closing it.
//
// The pinned URL rides on the tab's navigation entries (a session extended
// info handler), so Chrome's own session save, rebuild, restore and reopen
// carry it with the tab's history: no Koan storage.
// Note: .agents/notes/features/pinned-tabs.md

// Registers the pinned URL with Chrome's session serialization. Called once
// from ChromeBrowserMainParts, before any session is restored.
void RegisterPinnedTabSessionData();

// Chrome's close-tab command (Ctrl+W, Cmd+W, menus, the URL bar's command) on
// `browser`'s active tab. When that tab is pinned (and alone in the
// selection), resets and unloads it (ClosePinnedTab) and returns true;
// otherwise returns false and Chrome closes as usual.
bool HandleCloseTabCommand(BrowserWindowInterface* browser);

// The page a pinned `tab` belongs to; empty when `tab` isn't pinned.
GURL GetPinnedUrl(tabs::TabInterface* tab);

// A tab's pinned state changed: a tab just pinned takes its current page as
// its pinned URL.
void OnTabPinnedStateChanged(tabs::TabInterface* tab);

// Makes sure a pinned tab has a pinned URL (one pinned before this code ran,
// or by a path that didn't tell OnTabPinnedStateChanged, takes its current
// page) and that new pages keep it.
void EnsurePinnedTab(tabs::TabInterface* tab);

// The tab holds no page in memory: unloaded by Koan or Chrome, or restored
// and not yet shown.
bool IsTabUnloaded(tabs::TabInterface* tab);

// "Closes" a pinned tab: when it is the active tab, selects the tab used most
// recently before it (with no other tab, the tab just goes back to its pinned
// URL and stays); then unloads it. A tab away from its pinned URL goes back
// there first and unloads once that page has loaded (Zen's "reset, unload,
// switch").
void ClosePinnedTab(BrowserWindowInterface* browser, tabs::TabInterface* tab);

// Back to the pinned URL, now.
void ResetPinnedTab(tabs::TabInterface* tab);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_PINNED_TABS_H_
