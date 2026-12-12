// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_window_placement_logic.h"

#include <optional>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/geometry/rect.h"

namespace koan {
namespace {

// The Mac of issue #864: a 1470x956 pt screen, menu bar 33 pt, and the
// picker (1024x822) at x = -1302.
const gfx::Rect kBuiltIn(0, 33, 1470, 923);

TEST(KoanWindowPlacementTest, WhollyOnAScreenStays) {
  const std::vector<gfx::Rect> areas = {kBuiltIn};
  EXPECT_EQ(std::nullopt,
            BoundsOnVisibleScreen({223, 83, 1024, 822}, areas, kBuiltIn));
}

TEST(KoanWindowPlacementTest, WhollyOnTheSecondScreenStays) {
  const std::vector<gfx::Rect> areas = {kBuiltIn, {-1920, 0, 1920, 1080}};
  EXPECT_EQ(std::nullopt,
            BoundsOnVisibleScreen({-1500, 100, 1024, 822}, areas, kBuiltIn));
}

TEST(KoanWindowPlacementTest, OffEveryScreenIsCentredOnTheMainOne) {
  const std::vector<gfx::Rect> areas = {kBuiltIn};
  EXPECT_EQ(gfx::Rect(223, 83, 1024, 822),
            BoundsOnVisibleScreen({-1302, 83, 1024, 822}, areas, kBuiltIn));
}

TEST(KoanWindowPlacementTest, PartlyOffIsMovedIntoTheScreenShowingMost) {
  const gfx::Rect left(-1920, 0, 1920, 1080);
  const std::vector<gfx::Rect> areas = {kBuiltIn, left};
  // Mostly on the built-in screen, hanging off its bottom right.
  EXPECT_EQ(gfx::Rect(446, 134, 1024, 822),
            BoundsOnVisibleScreen({1000, 500, 1024, 822}, areas, kBuiltIn));
  // Mostly on the left screen, hanging off its top.
  EXPECT_EQ(gfx::Rect(-1800, 0, 1024, 822),
            BoundsOnVisibleScreen({-1800, -100, 1024, 822}, areas, kBuiltIn));
}

TEST(KoanWindowPlacementTest, LargerThanTheScreenIsShrunk) {
  const std::vector<gfx::Rect> areas = {kBuiltIn};
  EXPECT_EQ(gfx::Rect(0, 33, 1470, 923),
            BoundsOnVisibleScreen({-5000, 0, 1600, 1000}, areas, kBuiltIn));
  EXPECT_EQ(gfx::Rect(0, 33, 1470, 923),
            BoundsOnVisibleScreen({100, 0, 1600, 1000}, areas, kBuiltIn));
}

TEST(KoanWindowPlacementTest, NoFallbackUsesTheFirstScreen) {
  const std::vector<gfx::Rect> areas = {kBuiltIn};
  EXPECT_EQ(gfx::Rect(223, 83, 1024, 822),
            BoundsOnVisibleScreen({5000, 83, 1024, 822}, areas, gfx::Rect()));
}

TEST(KoanWindowPlacementTest, NothingKnownLeavesItAlone) {
  EXPECT_EQ(std::nullopt,
            BoundsOnVisibleScreen({-1302, 83, 1024, 822}, {}, kBuiltIn));
  const std::vector<gfx::Rect> areas = {kBuiltIn};
  EXPECT_EQ(std::nullopt, BoundsOnVisibleScreen({}, areas, kBuiltIn));
  const std::vector<gfx::Rect> all_empty = {gfx::Rect(), {10, 20, 0, 500}};
  EXPECT_EQ(std::nullopt, BoundsOnVisibleScreen({-1302, 83, 1024, 822},
                                                all_empty, gfx::Rect()));
}

TEST(KoanWindowPlacementTest, EmptyWorkAreaIsSkippedForFallback) {
  const std::vector<gfx::Rect> areas = {gfx::Rect(), kBuiltIn};
  EXPECT_EQ(gfx::Rect(223, 83, 1024, 822),
            BoundsOnVisibleScreen({5000, 83, 1024, 822}, areas, gfx::Rect()));
}

}  // namespace
}  // namespace koan
