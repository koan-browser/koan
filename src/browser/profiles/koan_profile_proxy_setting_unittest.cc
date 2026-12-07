// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/profiles/koan_profile_proxy_setting.h"

#include <string_view>

#include "base/json/json_reader.h"
#include "base/values.h"
#include "koan/browser/profiles/koan_profile_list.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::real_profiles {
namespace {

using containers::ProxySetting;

base::ListValue ListOf(std::string_view json) {
  return base::JSONReader::Read(json, base::JSON_PARSE_RFC)->GetList().Clone();
}

TEST(KoanProfileProxySettingTest, ReadsAListedProfilesValidSetting) {
  const base::ListValue list = ListOf(R"([
      {"dir": "Profile 1", "name": "Work",
       "proxy": {"server": "SOCKS5://127.0.0.1:1080"}},
      {"dir": "Profile 2", "name": "Box", "proxy": {"ssh": "me@box"}},
      {"dir": "Profile 3", "name": "Old",
       "proxy": {"server": "socks4://127.0.0.1:1080"}},
      {"dir": "Profile 4", "name": "Direct"},
      {"dir": "Default", "name": "Host",
       "proxy": {"server": "socks5://127.0.0.1:1080"}},
      {"dir": "Profile 2", "name": "Again", "proxy": {"ssh": "other"}}])");
  // Canonical, as a container's.
  EXPECT_EQ(ProxySetting{.server = "socks5://127.0.0.1:1080"},
            ProfileProxySetting(list, "Profile 1"));
  // The first entry of a folder, as ParseProfiles() reads the list.
  EXPECT_EQ(ProxySetting{.ssh = "me@box"},
            ProfileProxySetting(list, "Profile 2"));
  // SOCKS4 resolves names on this machine: no proxy, as for a container.
  EXPECT_FALSE(ProfileProxySetting(list, "Profile 3"));
  EXPECT_FALSE(ProfileProxySetting(list, "Profile 4"));
  // Not one of Koan's profiles.
  EXPECT_FALSE(ProfileProxySetting(list, "Default"));
  EXPECT_FALSE(ProfileProxySetting(list, "Profile 9"));
}

TEST(KoanProfileProxySettingTest, SetSavesAndRemovesKeepingTheEntry) {
  base::ListValue list = ListOf(R"([
      {"dir": "Profile 1", "name": "Work", "color": 3}])");
  ASSERT_TRUE(SetProfileProxySetting(
      list, "Profile 1", ProxySetting{.server = "http://proxy.test:3128"}));
  EXPECT_EQ(ProxySetting{.server = "http://proxy.test:3128"},
            ProfileProxySetting(list, "Profile 1"));
  ASSERT_TRUE(
      SetProfileProxySetting(list, "Profile 1", ProxySetting{.ssh = "box"}));
  EXPECT_EQ(ProxySetting{.ssh = "box"}, ProfileProxySetting(list, "Profile 1"));
  // Its name and colour stay.
  const std::optional<KoanProfile> profile = FindProfile(list, "Profile 1");
  ASSERT_TRUE(profile);
  EXPECT_EQ("Work", profile->name);
  EXPECT_EQ(tab_groups::TabGroupColorId::kYellow, profile->color);

  ASSERT_TRUE(SetProfileProxySetting(list, "Profile 1", std::nullopt));
  EXPECT_FALSE(ProfileProxySetting(list, "Profile 1"));
  EXPECT_EQ(ListOf(R"([{"dir": "Profile 1", "name": "Work", "color": 3}])"),
            list);

  // A profile the list doesn't have: nothing changes.
  EXPECT_FALSE(
      SetProfileProxySetting(list, "Profile 2", ProxySetting{.ssh = "box"}));
  EXPECT_FALSE(
      SetProfileProxySetting(list, "Default", ProxySetting{.ssh = "box"}));
  EXPECT_EQ(ListOf(R"([{"dir": "Profile 1", "name": "Work", "color": 3}])"),
            list);
}

}  // namespace
}  // namespace koan::real_profiles
