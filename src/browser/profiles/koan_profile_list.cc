// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/profiles/koan_profile_list.h"

#include <algorithm>
#include <set>
#include <utility>

#include "base/files/file_path.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/common/chrome_constants.h"
#include "components/prefs/pref_service.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"

namespace koan::real_profiles {

namespace {

constexpr char kDirKey[] = "dir";
constexpr char kNameKey[] = "name";
constexpr char kColorKey[] = "color";

// The first entry of `list` that is `dir`'s.
base::DictValue* FindEntry(base::ListValue& list, std::string_view dir) {
  for (base::Value& entry : list) {
    base::DictValue* dict = entry.GetIfDict();
    const std::string* entry_dir = dict ? dict->FindString(kDirKey) : nullptr;
    if (entry_dir && *entry_dir == dir) {
      return dict;
    }
  }
  return nullptr;
}

bool IsColor(int value) {
  return value >= 0 &&
         value < static_cast<int>(tab_groups::TabGroupColorId::kNumEntries);
}

}  // namespace

bool IsValidProfileName(std::u16string_view name) {
  const std::u16string_view trimmed =
      base::TrimWhitespace(name, base::TRIM_ALL);
  return !trimmed.empty() && trimmed.size() <= kMaxProfileNameLength &&
         std::ranges::none_of(
             trimmed, [](char16_t c) { return base::IsUnicodeControl(c); });
}

bool IsProfileDir(std::string_view dir) {
  if (dir.empty() || dir == "." || dir == ".." ||
      dir == chrome::kInitialProfile ||
      dir == base::FilePath(chrome::kSystemProfileDir).AsUTF8Unsafe() ||
      dir == base::FilePath(chrome::kGuestProfileDir).AsUTF8Unsafe()) {
    return false;
  }
  return std::ranges::none_of(dir, [](char c) {
    return c == '/' || c == '\\' || static_cast<unsigned char>(c) < 0x20 ||
           c == 0x7f;
  });
}

std::vector<KoanProfile> ParseProfiles(const base::ListValue& list) {
  std::vector<KoanProfile> profiles;
  std::set<std::string> seen;
  for (const base::Value& entry : list) {
    const base::DictValue* dict = entry.GetIfDict();
    const std::string* dir = dict ? dict->FindString(kDirKey) : nullptr;
    const std::string* name = dict ? dict->FindString(kNameKey) : nullptr;
    if (!dir || !name || name->empty() || !IsProfileDir(*dir) ||
        !seen.insert(*dir).second) {
      continue;
    }
    const std::optional<int> color = dict->FindInt(kColorKey);
    profiles.push_back(
        {.dir = *dir,
         .name = *name,
         .color = color && IsColor(*color)
                      ? static_cast<tab_groups::TabGroupColorId>(*color)
                      : tab_groups::TabGroupColorId::kBlue});
  }
  return profiles;
}

std::optional<KoanProfile> FindProfile(const base::ListValue& list,
                                       std::string_view dir) {
  for (KoanProfile& profile : ParseProfiles(list)) {
    if (profile.dir == dir) {
      return std::move(profile);
    }
  }
  return std::nullopt;
}

std::optional<KoanProfile> AddProfile(
    base::ListValue& list,
    std::string_view dir,
    std::u16string_view name,
    base::span<const tab_groups::TabGroupColorId> palette) {
  if (!IsProfileDir(dir) || !IsValidProfileName(name) || palette.empty() ||
      FindEntry(list, dir)) {
    return std::nullopt;
  }
  const std::vector<KoanProfile> existing = ParseProfiles(list);
  tab_groups::TabGroupColorId color = palette[existing.size() % palette.size()];
  for (tab_groups::TabGroupColorId candidate : palette) {
    if (std::ranges::none_of(existing, [candidate](const KoanProfile& p) {
          return p.color == candidate;
        })) {
      color = candidate;
      break;
    }
  }
  KoanProfile profile{
      .dir = std::string(dir),
      .name = base::UTF16ToUTF8(base::TrimWhitespace(name, base::TRIM_ALL)),
      .color = color};
  list.Append(base::DictValue()
                  .Set(kDirKey, profile.dir)
                  .Set(kNameKey, profile.name)
                  .Set(kColorKey, static_cast<int>(profile.color)));
  return profile;
}

bool RenameProfile(base::ListValue& list,
                   std::string_view dir,
                   std::u16string_view name) {
  base::DictValue* entry = FindEntry(list, dir);
  if (!entry || !IsValidProfileName(name)) {
    return false;
  }
  entry->Set(kNameKey,
             base::UTF16ToUTF8(base::TrimWhitespace(name, base::TRIM_ALL)));
  return true;
}

bool SetProfileColor(base::ListValue& list,
                     std::string_view dir,
                     tab_groups::TabGroupColorId color) {
  base::DictValue* entry = FindEntry(list, dir);
  if (!entry || !IsColor(static_cast<int>(color))) {
    return false;
  }
  entry->Set(kColorKey, static_cast<int>(color));
  return true;
}

bool RemoveProfile(base::ListValue& list, std::string_view dir) {
  return list.EraseIf([dir](const base::Value& entry) {
    const base::DictValue* dict = entry.GetIfDict();
    const std::string* entry_dir = dict ? dict->FindString(kDirKey) : nullptr;
    return entry_dir && *entry_dir == dir;
  }) > 0;
}

bool IsListedProfilePath(const PrefService& local_state,
                         const base::FilePath& path) {
  return FindProfile(local_state.GetList(prefs::kRealProfiles),
                     path.BaseName().AsUTF8Unsafe())
      .has_value();
}

bool IsHostedProfilePath(const PrefService& local_state,
                         const base::FilePath& path) {
  // The list first: with none listed, no feature is looked up (some callers
  // may run early in startup).
  return IsListedProfilePath(local_state, path) &&
         features::IsRealProfilesEnabled();
}

std::string ListedSpaceProfile(const base::ListValue& list,
                               std::string_view stored) {
  return FindProfile(list, stored) ? std::string(stored) : std::string();
}

StoredSpaceProfile ReadSpaceProfile(const base::DictValue& space) {
  const std::string* profile = space.FindString(kSpaceProfileKey);
  const std::string* container = space.FindString(kSpaceContainerKey);
  return {.profile = profile ? *profile : std::string(),
          .container = container ? *container : std::string()};
}

void WriteSpaceProfile(base::DictValue& space, std::string_view profile) {
  if (profile.empty()) {
    space.Remove(kSpaceProfileKey);
  } else {
    space.Set(kSpaceProfileKey, profile);
  }
}

}  // namespace koan::real_profiles
