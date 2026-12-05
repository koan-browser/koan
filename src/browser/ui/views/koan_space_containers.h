// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_CONTAINERS_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_CONTAINERS_H_

#include "base/memory/scoped_refptr.h"

class BrowserWindowInterface;
class GURL;
struct NavigateParams;

namespace content {
class SiteInstance;
class WebContents;
}  // namespace content

namespace koan {

// CreateTargetContents() in browser_navigator.cc, for a new tab with no
// opener: the SiteInstance it starts in, or null for upstream's (the default
// partition). Zen's containers per Space (#318,
// .agent/notes/upstream/space-containers.md): a tab no page opened (Cmd+T,
// the URL bar, bookmarks, links from other apps, New Split) opens in its
// Space's container; a tab a page opened keeps the page's partition
// (koan::containers::SiteInstanceForNewTab()); a routed tab takes its route's
// Space's container. Windows without Spaces and pinned tabs: the page's
// partition only, as before.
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

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_CONTAINERS_H_
