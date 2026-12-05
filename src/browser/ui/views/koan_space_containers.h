// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_CONTAINERS_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_CONTAINERS_H_

#include <string>

#include "base/memory/scoped_refptr.h"

class BrowserWindowInterface;
class GURL;
struct NavigateParams;

namespace content {
class SiteInstance;
class WebContents;
}  // namespace content

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace koan {

// CreateTargetContents() in browser_navigator.cc, for a new tab with no
// opener: the SiteInstance it starts in, or null for upstream's (the default
// partition). Containers per Space (#318,
// .agent/notes/upstream/space-containers.md), as Arc's profiles (#744): a tab
// opens in the container of the Space it opens in (Cmd+T, the URL bar,
// bookmarks, links from other apps, New Split, a page's links, extensions),
// or of the Space a route sends it to. An agent's page's tabs keep its
// partition (koan::containers::SiteInstanceForNewTab()). Windows without
// Spaces and pinned tabs: the page's partition only, as before.
scoped_refptr<content::SiteInstance> SiteInstanceForNewTab(
    const NavigateParams& params,
    const GURL& url);

// Switch to Tab (#743): whether `tab`, an open tab, is left out of the open
// tabs the URL bar of `window` (the window being typed in) offers and
// switches to, and of the tabs Navigate() looks in for a kSwitchToTab or
// kSingletonTab (GetIndexOfExistingTabMatchingURL(), any window): a tab of
// another profile than `window`'s active Space's (koan::CanSwitchToTab(),
// koan_switch_to_tab.h), and an agent's tab. A window without Spaces has
// its active tab's profile. With no `window`, only an agent's tab is.
bool IsOutsideSpaceProfile(BrowserWindowInterface* window,
                           content::WebContents* tab);

// Arc's rule for profiles (#744): a user's tab in a Space is in that Space's
// profile. Whether `tab`, in a Space whose container is `space_container`
// (Serialize()d, empty for none), has to be reopened for that
// (containers::MustReopenInSpaceProfile()). Not an agent's tab or one an
// agent holds, a page no container holds (chrome://settings), window.open()'s
// tab before its first page, a deleted profile's tab (it is closing),
// window sync's placeholder for a page in another window, or a tab reopened
// there already that still isn't in it (logged once: nothing reopens a tab
// on every update).
bool MustReopenInSpaceProfile(tabs::TabInterface* tab,
                              const std::string& space_container);

// Reopens `tab` in `space_container` if MustReopenInSpaceProfile(), in place:
// a new WebContents in that partition takes the place of the tab's
// (TabStripModel::DiscardWebContents(), as a discard does), so the tab keeps
// its index, Space, selection, split, folder, pinned state and Koan data. Its
// back/forward list comes along as a session restore brings it back (no
// SiteInstance of the old partition), and its page loads again with the
// profile's cookies and storage: at once if it is shown, else when it is. A
// page still on its way to its first document goes there. Returns whether it
// reopened the tab. Not from inside a tab strip's notifications or a tab
// drag's callbacks: post it.
bool ReopenInSpaceProfile(tabs::TabInterface* tab,
                          const std::string& space_container);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_CONTAINERS_H_
