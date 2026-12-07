// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/profiles/koan_profile_proxy_setting.h"

#include "koan/browser/profiles/koan_profile_list.h"

namespace koan::real_profiles {

namespace {

constexpr char kDirKey[] = "dir";

// The entry of `dir`'s profile, the first with its folder (as
// ParseProfiles() reads it), if `list` has the profile. `Dict` is
// base::DictValue, const or not, as `List` is.
template <typename Dict, typename List>
Dict* EntryOf(List& list, std::string_view dir) {
  if (!FindProfile(list, dir)) {
    return nullptr;
  }
  for (auto& entry : list) {
    Dict* dict = entry.GetIfDict();
    const std::string* entry_dir = dict ? dict->FindString(kDirKey) : nullptr;
    if (entry_dir && *entry_dir == dir) {
      return dict;
    }
  }
  return nullptr;
}

}  // namespace

std::optional<containers::ProxySetting> ProfileProxySetting(
    const base::ListValue& list,
    std::string_view dir) {
  const base::DictValue* entry = EntryOf<const base::DictValue>(list, dir);
  return entry
             ? containers::ProxySettingFromValue(entry->Find(kProfileProxyKey))
             : std::nullopt;
}

bool SetProfileProxySetting(
    base::ListValue& list,
    std::string_view dir,
    const std::optional<containers::ProxySetting>& setting) {
  base::DictValue* entry = EntryOf<base::DictValue>(list, dir);
  if (!entry) {
    return false;
  }
  if (setting) {
    entry->Set(kProfileProxyKey, containers::ProxySettingToValue(*setting));
  } else {
    entry->Remove(kProfileProxyKey);
  }
  return true;
}

}  // namespace koan::real_profiles
