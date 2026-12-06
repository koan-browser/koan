// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_PINNED_TABS_H_
#define KOAN_BROWSER_KOAN_PINNED_TABS_H_

#include "base/callback_list.h"
#include "base/functional/callback_forward.h"

class BrowserWindowInterface;
class GURL;
class PrefRegistrySimple;

namespace tabs {
class TabInterface;
}

namespace koan {

// Pinned tabs and tiles (Essentials) belong to the profile: it keeps one
// ordered list of entries {id, pinned URL, title, tile}, tiles first, and
// every normal window of the profile shows each entry as a Chrome pinned tab
// in that order (unloaded until selected). Only the list is shared: each
// window's tab has its own page and history. A user's action in a window
// (pin, unpin, the tab menu's Close, reorder, tile on or off) changes the
// list; every window is then brought back in line with it.
//
// A tab knows its entry by an id saved on its navigation entries (a session
// extended info handler), so Chrome's session restore, crash restore and
// reopen-closed-tab carry it. The list is a profile pref, written to disk at
// once; an off-the-record profile keeps its own list in memory.
//
// Closing a pinned tab (Ctrl+W, its close button) sends it back to its pinned
// URL and unloads it instead of closing it.
// Note: .agents/notes/features/pinned-tabs.md
// Decision: .agents/notes/decisions/2026-12-06-pinned-set-per-profile.md

// Most tiles a profile can have (Zen's zen.tabs.essentials.max).
inline constexpr int kMaxPinnedTiles = 12;

// Registers the session data and starts keeping windows in line with their
// profile's list. Called once from ChromeBrowserMainParts, before any
// session is restored.
void StartPinnedTabs();

// The profile pref holding the list. Called from the profile's
// RegisterProfilePrefs().
void RegisterPinnedTabPrefs(PrefRegistrySimple* registry);

// Chrome's close-tab command (Ctrl+W, Cmd+W, menus, the URL bar's command) on
// `browser`'s active tab. When that tab is pinned (and alone in the
// selection), resets and unloads it (ClosePinnedTab) and returns true;
// otherwise returns false and Chrome closes as usual.
bool HandleCloseTabCommand(BrowserWindowInterface* browser);

// The page a pinned `tab` belongs to; empty when `tab` isn't pinned.
GURL GetPinnedUrl(tabs::TabInterface* tab);

// `tab` is pinned as a tile.
bool IsPinnedTile(tabs::TabInterface* tab);

// `tab` can become a tile: it isn't one and the tiles aren't full.
bool CanBePinnedTile(tabs::TabInterface* tab);

// Makes `tab` a tile (`tile`) or a pinned row, at `index` among the tiles or
// among the pinned rows (clamped), pinning it first when it isn't. False when
// it should become a tile and the tiles are full.
bool PlacePinnedTab(BrowserWindowInterface* browser,
                    tabs::TabInterface* tab,
                    bool tile,
                    int index);

// Runs `callback` after every pass that brings windows in line with their
// lists, i.e. whenever a pin or tile may have changed anywhere.
base::CallbackListSubscription AddPinnedTabsChangedCallback(
    base::RepeatingClosure callback);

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
