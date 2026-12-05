// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_ACTIVE_PROFILE_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_ACTIVE_PROFILE_H_

#include "base/functional/function_ref.h"

class BrowserWindowInterface;
class DownloadBubbleUpdateService;
class OmniboxController;
class Profile;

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

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_ACTIVE_PROFILE_H_
