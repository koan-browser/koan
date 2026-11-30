// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/koan_folder_tree.h"

#include <map>
#include <utility>

namespace koan::folder_tree {

bool Repair(std::vector<Node>& nodes) {
  bool changed = false;
  if (nodes.size() > kMaxFolders) {
    nodes.resize(kMaxFolders);
    changed = true;
  }
  const size_t count = nodes.size();
  // Where each id is (the first folder with it).
  std::map<int, size_t> index;
  for (size_t i = 0; i < count; ++i) {
    index.emplace(nodes[i].id, i);
  }
  // Each folder's parent, by its place: `count` for none.
  std::vector<size_t> parent(count, count);
  for (size_t i = 0; i < count; ++i) {
    Node& node = nodes[i];
    if (!node.parent) {
      continue;
    }
    const auto it = index.find(node.parent);
    if (it == index.end() || it->second == i ||
        (node.space && nodes[it->second].space &&
         node.space != nodes[it->second].space)) {
      node.parent = 0;
      changed = true;
      continue;
    }
    parent[i] = it->second;
  }

  // Each folder's depth, walking up from it until a folder whose depth is
  // known or the top level. A walk that comes back to a folder on its own
  // path found a cycle: the last folder of the path leaves it.
  std::vector<int> depth(count, -1);
  // The walk that last went through a folder, plus one.
  std::vector<size_t> seen_by(count, 0);
  std::vector<size_t> path;
  for (size_t start = 0; start < count; ++start) {
    path.clear();
    for (size_t i = start; i < count && depth[i] < 0; i = parent[i]) {
      if (seen_by[i] == start + 1) {
        parent[path.back()] = count;
        nodes[path.back()].parent = 0;
        changed = true;
        break;
      }
      seen_by[i] = start + 1;
      path.push_back(i);
    }
    for (auto it = path.rbegin(); it != path.rend(); ++it) {
      depth[*it] = parent[*it] == count ? 0 : depth[parent[*it]] + 1;
    }
  }

  // Too deep: up next to the parent's parent, parents first (by depth), so
  // a folder's parent is already where it stays.
  std::vector<std::vector<size_t>> by_depth;
  for (size_t i = 0; i < count; ++i) {
    const size_t d = static_cast<size_t>(depth[i]);
    if (d >= by_depth.size()) {
      by_depth.resize(d + 1);
    }
    by_depth[d].push_back(i);
  }
  for (const std::vector<size_t>& level : by_depth) {
    for (size_t i : level) {
      size_t up = parent[i];
      depth[i] = up == count ? 0 : depth[up] + 1;
      if (depth[i] < kMaxDepth) {
        continue;
      }
      // (The parent is at the deepest level, so this goes up once.)
      while (depth[up] > kMaxDepth - 2) {
        up = parent[up];
      }
      parent[i] = up;
      nodes[i].parent = nodes[up].id;
      depth[i] = depth[up] + 1;
      changed = true;
    }
  }
  return changed;
}

std::vector<Entry> Walk(const std::vector<Node>& nodes) {
  // Each folder's subfolders, in order.
  using Children = std::map<int, std::vector<size_t>>;
  Children children;
  for (size_t i = 0; i < nodes.size(); ++i) {
    children[nodes[i].parent].push_back(i);
  }
  struct Level {
    // The subfolders of one folder.
    Children::const_iterator folders;
    size_t next;
    int root_collapsed;
  };
  std::vector<Entry> entries;
  std::vector<Level> stack;
  std::vector<bool> visited(nodes.size());
  if (const auto top = children.find(0); top != children.end()) {
    stack.push_back({top, 0, 0});
  }
  // Each folder is shown once (with unique ids it can only be reached once
  // anyway), so the walk takes O(F) steps and the stack is never deeper
  // than F.
  while (!stack.empty()) {
    Level& level = stack.back();
    if (level.next == level.folders->second.size()) {
      stack.pop_back();
      continue;
    }
    const size_t i = level.folders->second[level.next++];
    if (visited[i]) {
      continue;
    }
    visited[i] = true;
    const Node& node = nodes[i];
    const int root_collapsed = level.root_collapsed ? level.root_collapsed
                               : node.collapsed     ? node.id
                                                    : 0;
    entries.push_back({.id = node.id,
                       .depth = static_cast<int>(stack.size()) - 1,
                       .root_collapsed = root_collapsed});
    if (const auto sub = children.find(node.id);
        node.id && sub != children.end()) {
      stack.push_back({sub, 0, root_collapsed});
    }
  }
  return entries;
}

}  // namespace koan::folder_tree
