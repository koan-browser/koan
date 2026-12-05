// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_PROFILES_KOAN_REAL_PROFILES_H_
#define KOAN_BROWSER_PROFILES_KOAN_REAL_PROFILES_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/functional/callback_forward.h"
#include "components/tab_groups/tab_group_color.h"
#include "koan/browser/profiles/koan_profile_list.h"

class ChromeBrowserMainExtraParts;
class Profile;

// Koan's real profiles, the browser side (#749, tracker #742,
// .agent/notes/upstream/real-profiles.md). With features::kKoanRealProfiles
// on, each Koan profile is a Chromium profile of its own ("User
// Data/Profile N") made through ProfileManager, listed in
// prefs::kRealProfiles (koan_profile_list.h) and omitted from Chromium's own
// profile lists (the picker, the profile menu). "Default" stays the host
// profile that owns every Koan window. Every listed profile loads at startup,
// before the windows are restored, and stays loaded. Which profile a Space
// uses is the Space's (KoanWorkspaceController::SpaceData::profile); its tabs
// opening there is #750.
namespace koan::real_profiles {

// features::kKoanRealProfiles. Off, nothing here runs and Koan's profiles
// are containers (#318).
bool IsEnabled();

// The colours a profile can have: the containers', in Firefox's order.
base::span<const tab_groups::TabGroupColorId> Palette();

// Koan's profiles (prefs::kRealProfiles), in the order they were made.
std::vector<KoanProfile> GetProfiles();
std::optional<KoanProfile> FindProfile(std::string_view dir);

// A Space's stored profile (its Space data, a tab's session data) if it is
// still listed, else empty for Default (ListedSpaceProfile()).
std::string SpaceProfileIfListed(std::string_view stored);

// The full path of the profile folder `dir`.
base::FilePath PathOf(std::string_view dir);
// The loaded profile in `dir`, or null.
Profile* GetLoadedProfile(std::string_view dir);
// The Koan profile `profile` (or its off-the-record profile) is, by folder;
// empty for Default and any profile Koan doesn't list.
std::string DirOf(const Profile* profile);

// New Profile: makes a profile through ProfileManager, named `name`, omitted
// from Chromium's lists, and lists it with the first free colour. Returns its
// folder at once; it loads in the background and stays loaded. Nullopt for
// a name IsValidProfileName() refuses, or when profiles can't be made (the
// flag off, multiple profiles off by policy).
std::optional<std::string> CreateProfile(std::u16string_view name);

// Rename (in the list and Chromium's profile attributes) and change colour.
// False for a refused name or colour, or a profile the list doesn't have.
bool RenameProfile(std::string_view dir, std::u16string_view name);
bool SetProfileColor(std::string_view dir, tab_groups::TabGroupColorId color);

// Clear Data: the profile's cookies, site data and cache. Runs `done` when
// cleared; false (and never runs `done`) for a profile that isn't listed and
// loaded.
bool ClearProfileData(std::string_view dir, base::OnceClosure done);

// Delete: out of the list, then Chromium deletes the profile, folder and all
// (DeleteProfileHelper). The caller has closed the tabs of the profile in
// Koan's windows and moved its Spaces to Default first. False (and nothing
// done) for a profile the list doesn't have.
bool DeleteProfile(std::string_view dir);

// Koan's part of startup: omits the listed profiles from Chromium's lists
// before the launch picker is decided on (PreProfileInit()), and loads them
// all once the initial profile is (PostProfileInit()), before the windows are
// restored (PreBrowserStart()). Added in ChromeBrowserMainParts::Create().
std::unique_ptr<ChromeBrowserMainExtraParts> CreateMainParts();

}  // namespace koan::real_profiles

#endif  // KOAN_BROWSER_PROFILES_KOAN_REAL_PROFILES_H_
