// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_PROFILES_KOAN_REAL_PROFILES_H_
#define KOAN_BROWSER_PROFILES_KOAN_REAL_PROFILES_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/functional/callback_forward.h"
#include "components/tab_groups/tab_group_color.h"
#include "koan/browser/profiles/koan_profile_list.h"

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
// The host, Default, whose windows hold every Koan profile's tabs, if it is
// loaded. Its Spaces are the ones window sync lists (each with its profile),
// and Koan's settings are its prefs (koan::KoanPrefsOf(), #759).
Profile* GetHostProfile();

// New Profile: makes a profile through ProfileManager, named `name`, omitted
// from Chromium's lists, and lists it with the first free colour. Returns its
// folder at once; it loads in the background and stays loaded. Nullopt for
// a name IsValidProfileName() refuses, or when profiles can't be made (the
// flag off, multiple profiles off by policy).
std::optional<std::string> CreateProfile(std::u16string_view name);

// The listed profile named `name` (trimmed), the first made, if any: an
// import reuses it for a source profile of that name (#758).
std::optional<KoanProfile> FindProfileNamed(std::u16string_view name);

// A folder for a new profile, numbered on as ProfileManager numbers them
// (GenerateNextProfileDirectoryPath(), as CreateMultiProfileAsync()), with
// no attributes entry and no deletion pending. A leftover folder of that
// name may still be on disk: the caller looks, off the UI thread, and asks
// again if so. Nullopt when profiles can't be made.
std::optional<std::string> NextProfileDirCandidate();

// Makes the profile in `dir` (a NextProfileDirCandidate()), named `name`,
// whose folder may already hold files put there before it first loads (an
// import's site storage, #758): its attributes entry (as
// CreateMultiProfileAsync() adds it before the profile is made, so the
// profile takes its name), Koan's list with the first free colour, omitted
// from Chromium's lists; then it loads in the background, stays loaded, and
// `loaded` runs with it, or with null if it couldn't be made (it then leaves
// the list). False, and `loaded` never runs, for a name IsValidProfileName()
// refuses, a folder Koan or Chromium has already, or the flag off.
bool CreateProfileAt(std::string_view dir,
                     std::u16string_view name,
                     base::OnceCallback<void(Profile*)> loaded);

// Rename (in the list and Chromium's profile attributes) and change colour.
// False for a refused name or colour, or a profile the list doesn't have.
bool RenameProfile(std::string_view dir, std::u16string_view name);
bool SetProfileColor(std::string_view dir, tab_groups::TabGroupColorId color);

// Clear Data: the profile's cookies, site data and cache. Runs `done` when
// cleared; false (and never runs `done`) for a profile that isn't listed and
// loaded.
bool ClearProfileData(std::string_view dir, base::OnceClosure done);

// Delete: out of the list, then Chromium deletes the profile, folder and all
// (DeleteProfileHelper). The caller has made sure no Space uses it (Arc's
// rule, #759) and closed its tabs in Koan's windows first. False (and
// nothing done) for a profile the list doesn't have, Default included.
bool DeleteProfile(std::string_view dir);

}  // namespace koan::real_profiles

#endif  // KOAN_BROWSER_PROFILES_KOAN_REAL_PROFILES_H_
