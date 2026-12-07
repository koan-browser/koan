// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_CONTAINERS_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_CONTAINERS_H_

#include <optional>
#include <string>

#include "base/functional/callback_helpers.h"
#include "base/memory/scoped_refptr.h"
#include "components/tab_groups/tab_group_id.h"

class BrowserWindowInterface;
class GURL;
class Profile;
struct NavigateParams;

namespace content {
class BrowserContext;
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
// partition (koan::containers::SiteInstanceForNewTab()), and an agent's tab
// with processes of its own (in a real profile, #760) opens its tabs in its
// profile, with processes of their own. Windows without
// Spaces and pinned tabs: the page's partition only, as before. With real
// profiles on, a tab whose profile (ProfileForNewTab()) isn't the window's
// starts in a new SiteInstance of that profile.
scoped_refptr<content::SiteInstance> SiteInstanceForNewTab(
    const NavigateParams& params,
    const GURL& url);

// --- Real profiles (features::kKoanRealProfiles, #750, tracker #742) ---
//
// The window's profile (the host, Default) owns every Koan window, and a
// Space with a real profile has its tabs as WebContents of that profile in
// the window's one tab strip (.agent/notes/upstream/real-profiles.md). With
// the flag off, every function here returns the window's profile.

// The profile a new tab of `space` in `window` is created in: the Space's
// real profile once it is loaded, else the window's. chrome://settings stays
// the window's (a profile's own settings are opened from Settings >
// Profiles, #759). For the tabs Koan
// makes outside Navigate(): Glance, the quick window. (Not the Space's empty
// tab, the window's: ProfileForNavigation().)
Profile* ProfileForSpaceTab(BrowserWindowInterface* window,
                            const std::optional<tab_groups::TabGroupId>& space,
                            const GURL& url);

// The profile the window's own UI shows a profile's data from (#755): the
// URL bar's suggestions and search engines, the downloads bubble, the
// Library's downloads, extension side-panel entries. In a window with
// Spaces, the active Space's (ProfileForSpaceTab()); in one without, its
// active tab's when Koan hosts that profile; else the window's.
Profile* ActiveProfileOf(BrowserWindowInterface* window);

// The profile of the new tab Navigate() makes for `params` (no tab to
// navigate yet). In order:
// - an opener's (window.open() shares its BrowsingInstance);
// - an extension page's (its links; the PDF viewer's tabs), when Koan hosts
//   that profile;
// - in a window with Spaces, ProfileForSpaceTab() of the Space it lands in
//   (the one asked for, a page's own, else the active one; a route's);
// - in a normal window without Spaces (a New Blank Window), the source
//   page's, when Koan hosts it;
// - else the window's (Incognito, popups, app windows).
Profile* ProfileForNewTab(const NavigateParams& params, const GURL& url);

// OpenTabHelper::OpenTab() (chrome.tabs.create()), before it navigates: a
// new tab an extension of `profile` opens goes to the first Space of
// `profile` when the Space it would land in has another profile (at the top
// of it, as PlaceUnindexedTab() puts a new tab; its end with
// zen.view.show-newtab-button-top off), and so is made in `profile`. Upstream
// names no extension in the NavigateParams. When the window has no Space of
// `profile` (or no Spaces), the window opens it as a tab of `profile` in a
// new Space of it (#754, koan_profile_windows.h) until the result goes, which
// the caller keeps until it has navigated; an Essential (pinned) is made in
// `profile` the same way, in no Space. Nothing with real profiles off.
[[nodiscard]] base::ScopedClosureRunner PlaceExtensionTab(
    Profile* profile,
    NavigateParams& params);

// NavigateImpl() in browser_navigator.cc, where upstream drops the source
// (opener, referrer, source contents) of a navigation from another profile
// than the window's: the profile the navigation's tab is in. `target` is the
// tab already chosen (a singleton, the contents to insert) or null; the
// current tab's, or ProfileForNewTab() for a new one. So a link or the URL
// bar in a Space's tab keeps its source, and only a tab that lands in
// another profile loses it. The Space's empty tab stays the window's (it
// holds the Space across a restart until #752): a page loaded in it opens in
// a new tab of the Space's profile instead (`params.disposition`).
Profile* ProfileForNavigation(NavigateParams& params,
                              content::WebContents* target);

// CreateTargetContents(): the browser context the new tab is created in, its
// first SiteInstance's (`site_instance`, an opener's or
// SiteInstanceForNewTab()'s), else the window's.
content::BrowserContext* BrowserContextForNewTab(
    const NavigateParams& params,
    content::SiteInstance* site_instance);

// Whether `params` comes from a page of another profile than its window's
// (a Space's real profile): web-app navigation capturing, which would take
// the link into an app window of the window's profile, is off for it.
bool IsFromOtherProfile(const NavigateParams& params);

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
// on every update). With real profiles on, a tab of another real profile
// than its Space's (ProfileForSpaceTab()) has to be reopened too (#756),
// unless that profile is being deleted.
bool MustReopenInSpaceProfile(tabs::TabInterface* tab,
                              const std::string& space_container);
// The same for `tab` to be in `space_profile` (a Space's real profile, or the
// window's) and its container `space_container`: for a move into a Space it
// isn't in yet, or a Space whose profile is about to change (Arc's question,
// #756).
bool MustReopenInSpaceProfile(tabs::TabInterface* tab,
                              Profile* space_profile,
                              const std::string& space_container);

// Reopens `tab` in its Space's profile and `space_container` if
// MustReopenInSpaceProfile(). In the same profile, in place: a new
// WebContents in that partition takes the place of the tab's
// (TabStripModel::DiscardWebContents(), as a discard does), so the tab keeps
// its index, Space, selection, split, folder, pinned state and Koan data.
// Across real profiles (#756), where a TabModel can't take another profile's
// WebContents (TabModel::DiscardContents() CHECKs it, and the tab's features
// are its profile's): a new tab with the new WebContents is inserted at its
// index, in its Space, split, folder, selection and pinned state, with its
// Koan data, and the old tab is deleted (no Recently Closed entry; extensions
// see a tab removed and one created). Either way its back/forward list comes
// along as a session restore brings it back (no SiteInstance of the old
// partition), and its page loads again with the profile's cookies and
// storage: at once if it is shown, else when it is. A page still on its way
// to its first document goes there. Returns the tab now in its place (`tab`,
// or the new tab across profiles), or null if it wasn't reopened. Not from
// inside a tab strip's notifications or a tab drag's callbacks: post it.
tabs::TabInterface* ReopenInSpaceProfile(tabs::TabInterface* tab,
                                         const std::string& space_container);

// Whether `contents` was made by ReopenInSpaceProfile(): its history is the
// tab's it replaced, so it is no new page for Space routing.
bool WasReopenedInSpace(content::WebContents* contents);

// A tab that is about to go to another Space by itself: a new tab a route
// sends on (KoanSpaceRouting), or a tab of a real profile that #775's
// placement puts in a Space of its profile once its window has its Spaces
// (koan_profile_windows.cc). KoanWorkspaceController::
// MatchTabsToSpaceProfiles() leaves it alone until then, or it would reopen
// it in the Space it only passes through (#756).
void SetAwaitingSpace(content::WebContents* contents, bool awaiting);
bool IsAwaitingSpace(content::WebContents* contents);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_CONTAINERS_H_
