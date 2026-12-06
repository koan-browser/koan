// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_command_ranking_logic.h"

#include <string>
#include <vector>

#include "base/strings/string_number_conversions.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::command_ranking {
namespace {

TEST(KoanCommandRankingTest, UsedRisesToCap) {
  base::DictValue ranking;
  for (int i = 0; i < 8; ++i) {
    ApplyEngagement(ranking, "copy-url", {});
  }
  EXPECT_EQ(ranking.FindInt("copy-url"), kMaxScore);
  EXPECT_FALSE(ApplyEngagement(ranking, "copy-url", {}));
}

TEST(KoanCommandRankingTest, PassedOverSinksToFloor) {
  base::DictValue ranking;
  for (int i = 0; i < 8; ++i) {
    ApplyEngagement(ranking, std::nullopt, {"print"});
  }
  EXPECT_EQ(ranking.FindInt("print"), kMinScore);
}

TEST(KoanCommandRankingTest, UsedAndPassedOverInOneEngagement) {
  base::DictValue ranking;
  ranking.Set("reload", 2);
  EXPECT_TRUE(ApplyEngagement(ranking, "history",
                              {"reload", "history", "reload", "settings"}));
  EXPECT_EQ(ranking.FindInt("history"), 1);  // Used, not also passed over.
  EXPECT_EQ(ranking.FindInt("reload"), 1);   // Once, though named twice.
  EXPECT_EQ(ranking.FindInt("settings"), -1);
}

TEST(KoanCommandRankingTest, ZeroIsRemoved) {
  base::DictValue ranking;
  ranking.Set("find", 1);
  ApplyEngagement(ranking, std::nullopt, {"find"});
  EXPECT_FALSE(ranking.contains("find"));
  ranking.Set("find", -1);
  ApplyEngagement(ranking, "find", {});
  EXPECT_FALSE(ranking.contains("find"));
}

TEST(KoanCommandRankingTest, InvalidIdsIgnored) {
  base::DictValue ranking;
  EXPECT_FALSE(ApplyEngagement(ranking, "Copy URL",
                               {"", "a.b", std::string(65, 'a'), "x/y"}));
  EXPECT_TRUE(ranking.empty());
  EXPECT_TRUE(IsValidId("reset-command-ranking"));
  EXPECT_TRUE(IsValidId("zoom-in2"));
  EXPECT_FALSE(IsValidId("Zoom"));
}

TEST(KoanCommandRankingTest, OutOfRangeStoredValueIsClamped) {
  base::DictValue ranking;
  ranking.Set("quit", 40);
  ApplyEngagement(ranking, "quit", {});
  EXPECT_EQ(ranking.FindInt("quit"), kMaxScore);
  ranking.Set("quit", "junk");
  ApplyEngagement(ranking, "quit", {});
  EXPECT_EQ(ranking.FindInt("quit"), 1);
}

TEST(KoanCommandRankingTest, LowestScoresEvictedPastLimit) {
  base::DictValue ranking;
  for (size_t i = 0; i < kMaxEntries; ++i) {
    ranking.Set("c" + base::NumberToString(i), i % 2 ? 3 : -2);
  }
  ranking.Set("c0", -4);
  ApplyEngagement(ranking, "fresh", {});
  EXPECT_EQ(ranking.size(), kMaxEntries);
  EXPECT_FALSE(ranking.contains("c0"));  // The lowest.
  EXPECT_EQ(ranking.FindInt("fresh"), 1);
}

}  // namespace
}  // namespace koan::command_ranking
