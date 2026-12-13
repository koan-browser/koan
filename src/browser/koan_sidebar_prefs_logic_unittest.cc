// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_sidebar_prefs_logic.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace koan {
namespace {

TEST(KoanSidebarPrefsLogicTest, ZeroMeansResponsiveDefault) {
  EXPECT_EQ(0, ClampSidebarWidth(0));
}

TEST(KoanSidebarPrefsLogicTest, NegativeValuesResetToDefault) {
  EXPECT_EQ(0, ClampSidebarWidth(-1));
  EXPECT_EQ(0, ClampSidebarWidth(-250));
}

TEST(KoanSidebarPrefsLogicTest, PositiveValuesClampToMin) {
  EXPECT_EQ(kSidebarMinWidth, ClampSidebarWidth(1));
  EXPECT_EQ(kSidebarMinWidth, ClampSidebarWidth(kSidebarMinWidth - 1));
  EXPECT_EQ(kSidebarMinWidth, ClampSidebarWidth(kSidebarMinWidth));
}

TEST(KoanSidebarPrefsLogicTest, InRangeValuesPassThrough) {
  EXPECT_EQ(248, ClampSidebarWidth(248));
  EXPECT_EQ(320, ClampSidebarWidth(320));
  EXPECT_EQ(400, ClampSidebarWidth(400));
}

TEST(KoanSidebarPrefsLogicTest, ValuesAboveMaxClampToMax) {
  EXPECT_EQ(kSidebarMaxWidth, ClampSidebarWidth(kSidebarMaxWidth));
  EXPECT_EQ(kSidebarMaxWidth, ClampSidebarWidth(kSidebarMaxWidth + 1));
  EXPECT_EQ(kSidebarMaxWidth, ClampSidebarWidth(2000));
}

}  // namespace
}  // namespace koan
