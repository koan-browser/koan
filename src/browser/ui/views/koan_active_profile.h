// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_ACTIVE_PROFILE_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_ACTIVE_PROFILE_H_

#include <map>
#include <string>

#include "base/functional/function_ref.h"

class BrowserWindowInterface;
class DownloadBubbleUpdateService;
class OmniboxController;
class Profile;

namespace content {
class WebContents;
}  // namespace content

namespace sessions::tab_restore {
struct Entry;
}  // namespace sessions::tab_restore

namespace tabs {
class TabInterface;
}  // namespace tabs

// Real profiles (features::kKoanRealProfiles, #755, tracker #742): the
// window's own UI that shows a profile's data follows the profile of its
// active Space (ActiveProfileOf(), koan_space_containers.h), while the
// window stays the host's. KoanActiveProfileController applies it; these are
// the hooks upstream code calls. With the flag off, each returns or does what
// upstream did.
namespace koan {

// SelectedKeywordView (the URL bar's keyword chip): the profile whose search
// engines the omnibox of `controller` uses, the one its client was made for
// (koan_omnibox_profile.h); `profile` (the window's) without a controller.
Profile* OmniboxProfileOf(const OmniboxController* controller,
                          Profile* profile);

// DownloadBubbleUpdateService, where it tells windows about `profile`'s
// downloads (its `service`): runs `on_window` for each window whose download
// bubble shows them, in creation order, until it returns false. Upstream's
// are the windows of `profile`; with real profiles, the windows whose bubble
// shows `service` (a host window showing a Space's profile, and not a host
// window that shows another profile's).
void ForEachDownloadBubbleWindow(
    Profile* profile,
    const DownloadBubbleUpdateService* service,
    base::FunctionRef<bool(BrowserWindowInterface*)> on_window);

// DownloadBubbleUIController::GetForDownload(): whether the download bubble
// of `window` shows `profile`'s downloads though `window` isn't of
// `profile` (real profiles only).
bool ShowsDownloadsOf(BrowserWindowInterface* window, Profile* profile);

// ExtensionViewHostFactory::CreateSidePanelHost(): the profile an extension's
// side panel page is made in: for a tab's entry (`tab`), the tab's; for the
// window's entries, the window's active profile, whose extensions the
// window's ExtensionSidePanelManager lists.
Profile* ExtensionSidePanelProfile(BrowserWindowInterface* window,
                                   tabs::TabInterface* tab);

// --- A profile's bookmarks, reading list and history (#784) ---

// The profile whose bookmarks and reading list an action on `contents`, a tab
// of `window` (its active tab when null), reads and writes: Cmd+D and
// Bookmark This Page (chrome::BookmarkCurrentTab()), whether the tab can be
// bookmarked, the bookmark bubble and the editor it opens, Move to Reading
// List and marking a page read. With real profiles, the tab's own, so the
// star (BookmarkTabHelper reads the tab's) and the bubble agree; else, or for
// a tab of a profile Koan doesn't host, `window`'s.
Profile* TabDataProfile(BrowserWindowInterface* window,
                        content::WebContents* contents);

// `window` as its active profile sees it (KoanActiveProfileController): a
// KoanProfileWindow whose GetProfile() is that profile, which the window
// keeps until the profile goes, or `window` itself when it shows its own
// profile (always with the flag off). For the window UI upstream builds over
// a window that lists a profile's bookmarks: the bookmarks bar
// (BookmarkBarView) and the folder menus and context menus it opens, and the
// app menu's Bookmarks.
BrowserWindowInterface* ActiveProfileWindowOf(BrowserWindowInterface* window);

// RecentTabsSubMenuModel (the app menu's History): whether `entry` of the
// window's recently closed list, which holds every profile's closed tabs
// (#752), is left out: a closed tab of another profile than the one `window`
// shows (ActiveProfileOf()), as the Library's closed tabs. Windows, Spaces
// and splits are listed. False with the flag off.
bool HidesRecentlyClosedEntry(BrowserWindowInterface* window,
                              const sessions::tab_restore::Entry& entry);

// Whether a closed tab whose Koan session data is `data` (a recently closed
// tab's extra data, an auto-closed tab's) was a tab of `profile`, by the
// profile it restores into (kTabProfileSessionKey, #752): what the app
// menu's History and the Library's closed tabs list for `profile` with real
// profiles.
bool IsClosedTabOfProfile(const std::map<std::string, std::string>& data,
                          const Profile* profile);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_ACTIVE_PROFILE_H_
