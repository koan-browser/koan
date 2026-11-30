// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_IMPORT_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_IMPORT_H_

#include <stddef.h>

class Profile;

namespace koan {

namespace importer {
struct ImportedSpace;
struct ImportedSpaces;
}  // namespace importer

// The "Spaces and pinned tabs" import from Arc and Zen (#363; called by
// koan/browser/importer/koan_chromium_profile_importer.cc once `plan` is
// read). Makes the plan in `profile`'s most recently active window with
// Spaces, as Zen's import does (ZenMigrationUtils' applyArcSidebar()):
// - the Essentials first, at most Koan's 12; the others become pinned tabs
//   of the first imported Space (of the active one without any);
// - each Space at the end of the Spaces, not shown, with its name, emoji and
//   theme; the first one takes the active Space instead while that has no
//   pinned tabs and no folders (a fresh window's untouched Space);
// - its pinned tabs and folders (nested at most KoanFolderController's 5
//   deep; deeper ones' tabs go in the deepest folder), each tab unloaded,
//   with its pinned URL, title and label;
// - its open tabs (another Chromium browser's last session, #646), unloaded
//   with their back/forward history, after its pinned tabs; the tab the
//   source's window had selected is the one the Space shows (selected now
//   in the window's active Space);
// - each Space and Essential in its profile when the plan names one (Arc's
//   profiles, #481): the user's container of that name, made if missing
//   (Zen's containerIdForArcProfile()); none for Arc's default profile. An
//   active Space the user gave another profile isn't taken;
// - the plan's link rules (Arc's Air Traffic Control) as Space routes to the
//   Spaces made, after the user's own, and its default for links from other
//   apps while the user has none.
// Nothing changes on screen but the sidebar: the window stays on its tab,
// unless the active Space got open tabs with a selected one.
// Returns how many Spaces it made or took; 0 without a window to make them
// in.
size_t ImportSpaces(Profile* profile, const importer::ImportedSpaces& plan);

// The open tabs of one source profile (#646; `space`: its name, its profile
// as ImportedSpace::profile, its items and tabs, from importer::
// ReadOpenTabs()) in `target`'s window, as ImportSpaces() adds a Space's: in
// the Space of that name (and of that profile, when `space` names one) if
// the window has one, else in a new Space made as ImportSpaces() makes it.
// One source profile at a time, into the Koan profile its Space has (#656).
// Returns whether there was a window to write them in.
bool WriteOpenTabs(Profile* target, const importer::ImportedSpace& space);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_IMPORT_H_
