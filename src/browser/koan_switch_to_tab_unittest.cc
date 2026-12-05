// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/koan_switch_to_tab.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace koan {
namespace {

constexpr char kWork[] = "user:swork";
constexpr char kHome[] = "user:shome";

SwitchToTabCandidate WebTab(std::string profile) {
  return {.agent = false, .container_page = true, .profile = profile};
}

TEST(KoanSwitchToTabTest, OnlyTheWindowsProfile) {
  EXPECT_TRUE(CanSwitchToTab(kWork, WebTab(kWork)));
  EXPECT_FALSE(CanSwitchToTab(kWork, WebTab(kHome)));
  EXPECT_FALSE(CanSwitchToTab(kWork, WebTab("")));
}

TEST(KoanSwitchToTabTest, DefaultIsAProfileToo) {
  EXPECT_TRUE(CanSwitchToTab("", WebTab("")));
  EXPECT_FALSE(CanSwitchToTab("", WebTab(kWork)));
}

TEST(KoanSwitchToTabTest, PagesInNoContainerAreEveryones) {
  // chrome://settings, extension pages: upstream's singleton tabs.
  const SwitchToTabCandidate settings = {.container_page = false};
  EXPECT_TRUE(CanSwitchToTab(kWork, settings));
  EXPECT_TRUE(CanSwitchToTab("", settings));
}

TEST(KoanSwitchToTabTest, NeverAnAgentsTab) {
  for (const bool container_page : {true, false}) {
    for (const char* profile : {"", kWork}) {
      const SwitchToTabCandidate agent = {
          .agent = true, .container_page = container_page, .profile = profile};
      EXPECT_FALSE(CanSwitchToTab(profile, agent));
    }
  }
}

}  // namespace
}  // namespace koan
