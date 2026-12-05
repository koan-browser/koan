// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_PROFILES_KOAN_PROFILE_LIST_H_
#define KOAN_BROWSER_PROFILES_KOAN_PROFILE_LIST_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/values.h"
#include "components/tab_groups/tab_group_color.h"

class PrefService;

namespace base {
class FilePath;
}

// Koan's real profiles (#749, features::kKoanRealProfiles,
// .agent/notes/upstream/real-profiles.md): each Koan profile is a Chromium
// profile of its own, "User Data/Profile N", and Koan keeps the list of them
// (prefs::kRealProfiles, local state) with the name and colour its UI shows.
// "Default" is the host profile that owns every Koan window and is never
// listed. Pure logic over //base and the tab group colours; the browser side
// is koan_real_profiles.h.
namespace koan::real_profiles {

// One of Koan's profiles.
struct KoanProfile {
  // Its folder in "User Data" ("Profile 3"): its id everywhere in Koan.
  std::string dir;
  std::string name;
  // One of the containers' colours (Firefox's, as tab group colours).
  tab_groups::TabGroupColorId color = tab_groups::TabGroupColorId::kBlue;

  friend bool operator==(const KoanProfile&, const KoanProfile&) = default;
};

// The longest name a profile takes, in UTF-16 code units once trimmed: the
// containers' limit (containers::kMaxUserContainerNameLength).
inline constexpr size_t kMaxProfileNameLength = 64;

// Whether `name`, trimmed of white space at both ends, can name a profile:
// not empty, at most kMaxProfileNameLength, no control character. The New
// Profile dialog says which rule a name breaks with
// containers::CheckUserContainerName(), whose rules these are.
bool IsValidProfileName(std::u16string_view name);

// Whether `dir` can be a Koan profile's folder: one plain folder name of
// "User Data" (no separator, not "." or "..", no control character) that
// isn't the host's ("Default") or one of Chromium's own (the system and
// guest profiles').
bool IsProfileDir(std::string_view dir);

// The profiles of `list` (prefs::kRealProfiles), in order. Entries without a
// valid folder or a name, and repeated folders, are dropped; an unknown
// colour is blue.
std::vector<KoanProfile> ParseProfiles(const base::ListValue& list);

// The profile of `list` in `dir`, if listed.
std::optional<KoanProfile> FindProfile(const base::ListValue& list,
                                       std::string_view dir);

// Adds the profile in `dir`, named `name` (trimmed), to `list`, with the
// first colour of `palette` that no profile has yet, else the next one
// round (as the containers pick theirs). Nullopt, and `list` unchanged, for
// a folder IsProfileDir() refuses or `list` already has, a name
// IsValidProfileName() refuses, or an empty palette.
std::optional<KoanProfile> AddProfile(
    base::ListValue& list,
    std::string_view dir,
    std::u16string_view name,
    base::span<const tab_groups::TabGroupColorId> palette);

// Renames `dir`'s profile to `name` (trimmed), or sets its colour. False,
// and `list` unchanged, for a profile `list` doesn't have or a name
// IsValidProfileName() refuses.
bool RenameProfile(base::ListValue& list,
                   std::string_view dir,
                   std::u16string_view name);
bool SetProfileColor(base::ListValue& list,
                     std::string_view dir,
                     tab_groups::TabGroupColorId color);

// Takes `dir`'s entries out of `list`. False if it had none.
bool RemoveProfile(base::ListValue& list, std::string_view dir);

// Whether the profile at `path` (a full path in "User Data") is one of the
// profiles listed in `local_state`. For the omitted-entry check in
// chrome/browser/profiles/profile_attributes_entry.cc.
bool IsListedProfilePath(const PrefService& local_state,
                         const base::FilePath& path);

// Whether the profile at `path` (a full path, or a folder name) has no
// windows of its own (#751): features::kKoanRealProfiles is on and it is
// listed in `local_state`. Its tabs live in the host's windows, so it is
// never the last used profile nor one of the last active ones
// (chrome/browser/profiles/profile_manager.cc).
bool IsHostedProfilePath(const PrefService& local_state,
                         const base::FilePath& path);

// A Space's profile.

// The keys of a stored Space (prefs::kWorkspaceList's entries, window sync):
// its profile's folder, absent for Default; and the container (#318) that
// Spaces stored before, read for the migration (#757).
inline constexpr char kSpaceProfileKey[] = "profile";
inline constexpr char kSpaceContainerKey[] = "container";

// A Space's profile as stored (the Space data, a tab's session data): its
// folder if `list` has it, else empty for Default. A deleted profile's
// Spaces, and whatever still names it, read as Default.
std::string ListedSpaceProfile(const base::ListValue& list,
                               std::string_view stored);

// What a stored Space names: its profile (unchecked: ListedSpaceProfile()
// checks it against the list) and the container it named before.
struct StoredSpaceProfile {
  std::string profile;
  std::string container;

  friend bool operator==(const StoredSpaceProfile&,
                         const StoredSpaceProfile&) = default;
};
StoredSpaceProfile ReadSpaceProfile(const base::DictValue& space);

// Sets a stored Space's profile: the key is there only for a profile, so a
// Space that uses Default (every Space while kKoanRealProfiles is off) is
// stored as before. Its container is left alone.
void WriteSpaceProfile(base::DictValue& space, std::string_view profile);

}  // namespace koan::real_profiles

#endif  // KOAN_BROWSER_PROFILES_KOAN_PROFILE_LIST_H_
