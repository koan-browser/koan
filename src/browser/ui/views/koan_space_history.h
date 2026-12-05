// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_HISTORY_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_HISTORY_H_

#include <string>
#include <utility>
#include <vector>

#include "base/time/time.h"

class BrowserWindowInterface;
class GURL;
class Profile;

namespace content {
class WebContents;
}  // namespace content

namespace koan {

// The import into Koan profiles (#656,
// koan/browser/importer/koan_import_targets.h): tags with `container` (a
// Serialize()d saved user container) the visits an import just added to
// `profile`'s history for `visits` (each page's URL and the time of the
// visit it was given), so that they are that profile's (#474); then the
// URL bar's index is read again. Only a visit with no tag at exactly that
// time is tagged: HistoryService::AddPagesWithDetails() makes one per page,
// at its last visit. Called right after it, so the task runs after the
// import's on the history database's sequence.
void TagImportedVisits(Profile* profile,
                       const std::string& container,
                       std::vector<std::pair<GURL, base::Time>> visits);

// TabMatcherDesktop::GetOpenWebContents(): whether the URL bar of `profile`
// leaves out `contents`, an open tab, from Switch to Tab, its open-tab rows
// and the tabs search: a tab of another profile than the active Space's of
// the window being typed in (koan::IsOutsideSpaceProfile(),
// koan_space_containers.h, #743), whether or not Keep history apart for
// each profile is on (profiles are about cookies, not history). With real
// profiles (#755), the URL bar is the Space's profile's
// (koan_omnibox_profile.h): any tab of another profile than `profile`.
bool IsOutsideOmniboxProfile(Profile* profile, content::WebContents* contents);

// TabMatcherDesktop::GetOpenWebContents(): whether the URL bar of `profile`
// looks at the tabs of `window`, a window of another profile: with real
// profiles, a host window, which holds the tabs of Koan's real profiles
// (#755).
bool HostsProfileTabs(BrowserWindowInterface* window, Profile* profile);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_HISTORY_H_
