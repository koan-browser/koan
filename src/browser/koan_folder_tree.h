// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_FOLDER_TREE_H_
#define KOAN_BROWSER_KOAN_FOLDER_TREE_H_

#include <cstddef>
#include <vector>

// The shape of a window's Zen folders (KoanFolderController, the window-sync
// state's FolderRecords) as plain data: repairing a tree that came from
// outside the UI (prefs, session data, window sync; a hand edit or a damaged
// file can hold anything), and walking it in display order. Pure logic, so
// it is unit tested on its own, and iterative, so no input can overflow the
// stack (#675).
namespace koan::folder_tree {

// zen.folders.max-subfolders: folders nest at most this deep (depths 0 to
// kMaxDepth - 1).
inline constexpr int kMaxDepth = 5;
// At most this many folders in a window, and in the window-sync state. Far
// more than anyone makes by hand; it keeps a damaged file from making Koan
// build a row for each of a hundred thousand folders.
inline constexpr size_t kMaxFolders = 1000;

// A folder, as the tree needs it.
struct Node {
  // Unique and not 0.
  int id = 0;
  // The folder it is in; 0 at the top level.
  int parent = 0;
  // Its Space: folders of two Spaces never nest. 0 for a folder whose Space
  // isn't known yet, which may nest in any.
  int space = 0;
  bool collapsed = false;
};

// Repairs `nodes`, in their order, so that they form the tree the UI makes:
// - only the first kMaxFolders are kept;
// - a parent that isn't among them, is the folder itself, or is in another
//   Space counts as none (the folder goes to the top level);
// - a cycle of parents is broken where the walk up from a folder finds it
//   (that folder goes to the top level);
// - a folder deeper than kMaxDepth goes up, next to its parent's parent at
//   the deepest level, as KoanFolderController::CreateFolder() puts a
//   subfolder that would be too deep.
// A valid tree is left as it is. Returns whether anything changed.
// O(F log F) time and O(F) memory, with no recursion.
bool Repair(std::vector<Node>& nodes);

// A folder in display order.
struct Entry {
  int id = 0;
  int depth = 0;
  // The outermost collapsed folder among it and its parents, or 0: its
  // row is hidden when that is one of its parents, its tabs (but the active
  // one) when there is one.
  int root_collapsed = 0;
};

// The folders of `nodes` reachable from the top level, in display order:
// each folder, then its subfolders, siblings in their order in `nodes`.
// Folders whose parent isn't there (or that are in a cycle) are left out.
// O(F log F) time, with no recursion.
std::vector<Entry> Walk(const std::vector<Node>& nodes);

}  // namespace koan::folder_tree

#endif  // KOAN_BROWSER_KOAN_FOLDER_TREE_H_
