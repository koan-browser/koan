// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_PROFILES_KOAN_PROFILE_PROXY_SETTING_H_
#define KOAN_BROWSER_PROFILES_KOAN_PROFILE_PROXY_SETTING_H_

#include <optional>
#include <string_view>

#include "base/values.h"
#include "koan/browser/containers/koan_container_proxy.h"

// A proxy per real profile (#795, .agent/notes/upstream/real-profiles.md "A
// proxy per profile"): a Koan profile's proxy setting is kept with it in
// Koan's list (prefs::kRealProfiles, local state), as a container's is in
// koan.containers.user: {"dir", "name", "color", "proxy": {"server": ...} or
// {"ssh": ...}}. In local state, so that the migration (#757) can give a
// container's proxy to its profile before the profile first loads, and its
// first network context already goes through it. Pure logic; the browser
// side is koan_profile_proxy.h.
namespace koan::real_profiles {

// The key of a listed profile's proxy setting.
inline constexpr char kProfileProxyKey[] = "proxy";

// The proxy setting of `dir`'s profile in `list` (prefs::kRealProfiles), read
// as a container's (containers::ProxySettingFromValue()): nullopt for none,
// anything invalid, or a profile `list` doesn't have.
std::optional<containers::ProxySetting> ProfileProxySetting(
    const base::ListValue& list,
    std::string_view dir);

// Saves `setting` (nullopt: none) as `dir`'s profile's. False, and `list`
// unchanged, for a profile `list` doesn't have.
bool SetProfileProxySetting(
    base::ListValue& list,
    std::string_view dir,
    const std::optional<containers::ProxySetting>& setting);

}  // namespace koan::real_profiles

#endif  // KOAN_BROWSER_PROFILES_KOAN_PROFILE_PROXY_SETTING_H_
