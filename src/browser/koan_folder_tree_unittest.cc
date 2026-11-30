// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/koan_folder_tree.h"

#include <chrono>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace koan::folder_tree {
namespace {

// What Repair() and Walk() do with a damaged tree must stay fast: a budget
// far above what they take (milliseconds), far below the hang they replace.
constexpr auto kBudget = std::chrono::seconds(2);

// Folders 1 to `count`, each in the one before it.
std::vector<Node> Chain(int count) {
  std::vector<Node> nodes;
  nodes.reserve(count);
  for (int id = 1; id <= count; ++id) {
    nodes.push_back({.id = id, .parent = id - 1, .space = 1});
  }
  return nodes;
}

std::vector<int> Parents(const std::vector<Node>& nodes) {
  std::vector<int> parents;
  for (const Node& node : nodes) {
    parents.push_back(node.parent);
  }
  return parents;
}

// Checks what the UI relies on: every parent is there, in the same Space,
// and every folder is at most kMaxDepth - 1 deep (so Walk() shows them all).
void ExpectValid(const std::vector<Node>& nodes) {
  ASSERT_LE(nodes.size(), kMaxFolders);
  const std::vector<Entry> entries = Walk(nodes);
  EXPECT_EQ(nodes.size(), entries.size());
  for (const Entry& entry : entries) {
    EXPECT_GE(entry.depth, 0);
    EXPECT_LT(entry.depth, kMaxDepth);
  }
}

// #675: a chain of 100 000 folders (from a damaged or hand-edited window-sync
// state) crashed Koan at startup with a stack overflow.
TEST(KoanFolderTreeTest, DeepChainIsCappedAndFlattened) {
  std::vector<Node> nodes = Chain(100000);
  const auto start = std::chrono::steady_clock::now();
  EXPECT_TRUE(Repair(nodes));
  const std::vector<Entry> entries = Walk(nodes);
  EXPECT_LT(std::chrono::steady_clock::now() - start, kBudget);

  ASSERT_EQ(kMaxFolders, nodes.size());
  ExpectValid(nodes);
  // The first five nest as they were; the rest go next to the fifth, in the
  // fourth, in their order.
  for (int i = 0; i < kMaxDepth; ++i) {
    EXPECT_EQ(i, nodes[i].parent);
    EXPECT_EQ(i, entries[i].depth);
  }
  for (size_t i = kMaxDepth; i < nodes.size(); ++i) {
    EXPECT_EQ(kMaxDepth - 1, nodes[i].parent);
    EXPECT_EQ(kMaxDepth - 1, entries[i].depth);
    EXPECT_EQ(nodes[i].id, entries[i].id);
  }
}

// Walk() alone, on a deep chain nothing repaired: no recursion, so no
// overflow, and linear.
TEST(KoanFolderTreeTest, WalkHandlesADeepChainWithoutRepair) {
  const std::vector<Node> nodes = Chain(100000);
  const auto start = std::chrono::steady_clock::now();
  const std::vector<Entry> entries = Walk(nodes);
  EXPECT_LT(std::chrono::steady_clock::now() - start, kBudget);
  ASSERT_EQ(nodes.size(), entries.size());
  EXPECT_EQ(99999, entries.back().depth);
}

TEST(KoanFolderTreeTest, CyclesAreBroken) {
  // 1 -> 2 -> 3 -> 1, and 4 in 3; 5 in itself.
  std::vector<Node> nodes = {{.id = 1, .parent = 3},
                             {.id = 2, .parent = 1},
                             {.id = 3, .parent = 2},
                             {.id = 4, .parent = 3},
                             {.id = 5, .parent = 5}};
  // Nothing of the cycle can be reached from the top level.
  EXPECT_TRUE(Walk(nodes).empty());
  EXPECT_TRUE(Repair(nodes));
  ExpectValid(nodes);
  // The walk up from 1 (1, 3, 2) finds 1 again: 2, the last folder of its
  // path, goes to the top.
  EXPECT_EQ((std::vector<int>{3, 0, 2, 3, 0}), Parents(nodes));
}

TEST(KoanFolderTreeTest, LongCycleIsBroken) {
  std::vector<Node> nodes = Chain(kMaxFolders);
  nodes.front().parent = kMaxFolders;
  EXPECT_TRUE(Repair(nodes));
  ExpectValid(nodes);
}

TEST(KoanFolderTreeTest, UnknownParentsAndOtherSpacesGoToTheTop) {
  std::vector<Node> nodes = {{.id = 1, .space = 1},
                             {.id = 2, .parent = 42, .space = 1},
                             {.id = 3, .parent = 1, .space = 2},
                             // A Space not known yet nests anywhere.
                             {.id = 4, .parent = 1},
                             {.id = 5, .parent = 4, .space = 1}};
  EXPECT_TRUE(Repair(nodes));
  EXPECT_EQ((std::vector<int>{0, 0, 0, 1, 4}), Parents(nodes));
}

TEST(KoanFolderTreeTest, TenThousandFlatFolders) {
  std::vector<Node> nodes;
  for (int id = 1; id <= 10000; ++id) {
    nodes.push_back({.id = id, .space = 1});
  }
  const auto start = std::chrono::steady_clock::now();
  EXPECT_TRUE(Repair(nodes));
  const std::vector<Entry> entries = Walk(nodes);
  EXPECT_LT(std::chrono::steady_clock::now() - start, kBudget);
  ASSERT_EQ(kMaxFolders, nodes.size());
  ASSERT_EQ(kMaxFolders, entries.size());
  for (size_t i = 0; i < entries.size(); ++i) {
    EXPECT_EQ(static_cast<int>(i) + 1, entries[i].id);
    EXPECT_EQ(0, entries[i].depth);
  }
}

// Folders the UI makes (nesting at most five deep) are left exactly as they
// are, and shown in the same order as before.
TEST(KoanFolderTreeTest, NormalFoldersAreUnchanged) {
  // 1 [2 [3 [4 [5]]], 6], 7 [8], with 6 before 2 in the list.
  std::vector<Node> nodes = {
      {.id = 1, .space = 1},
      {.id = 6, .parent = 1, .space = 1},
      {.id = 2, .parent = 1, .space = 1, .collapsed = true},
      {.id = 3, .parent = 2, .space = 1},
      {.id = 4, .parent = 3, .space = 1, .collapsed = true},
      {.id = 5, .parent = 4, .space = 1},
      {.id = 7, .space = 1},
      {.id = 8, .parent = 7, .space = 1},
  };
  const std::vector<Node> before = nodes;
  EXPECT_FALSE(Repair(nodes));
  EXPECT_EQ(Parents(before), Parents(nodes));

  const std::vector<Entry> entries = Walk(nodes);
  std::vector<int> ids;
  std::vector<int> depths;
  std::vector<int> roots;
  for (const Entry& entry : entries) {
    ids.push_back(entry.id);
    depths.push_back(entry.depth);
    roots.push_back(entry.root_collapsed);
  }
  EXPECT_EQ((std::vector<int>{1, 6, 2, 3, 4, 5, 7, 8}), ids);
  EXPECT_EQ((std::vector<int>{0, 1, 1, 2, 3, 4, 0, 1}), depths);
  // The outermost collapsed folder: 2 for itself and everything in it.
  EXPECT_EQ((std::vector<int>{0, 0, 2, 2, 2, 2, 0, 0}), roots);
}

TEST(KoanFolderTreeTest, TooDeepSubtreeMovesUp) {
  // A chain of seven: 6 and 7 go next to 5, in 4.
  std::vector<Node> nodes = Chain(7);
  EXPECT_TRUE(Repair(nodes));
  EXPECT_EQ((std::vector<int>{0, 1, 2, 3, 4, 4, 4}), Parents(nodes));
  ExpectValid(nodes);
}

}  // namespace
}  // namespace koan::folder_tree
