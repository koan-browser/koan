// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_IMPORT_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_IMPORT_H_

#include <stddef.h>

#include <map>
#include <string>
#include <vector>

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
//
// With real profiles (#758, features::kKoanRealProfiles), `real_profiles`
// gives the folder of each imported profile's Koan profile by its name
// (ImportedSpace::profile, ImportedItem::profile; the import's targets,
// koan/browser/importer/koan_import_targets.h): the Spaces store it
// (SpaceData::profile) and their tabs restore into it
// (kTabProfileSessionKey), in place of user containers. A name it doesn't
// have, and the empty name, are Default's (the host). Null with the flag off.
using RealProfileDirs = std::map<std::u16string, std::string>;
size_t ImportSpaces(Profile* profile,
                    const importer::ImportedSpaces& plan,
                    const RealProfileDirs* real_profiles = nullptr);

// The open tabs of one source profile (#646; `space`: its items and tabs
// from importer::ReadOpenTabs(), its name and profile) in `target`'s window,
// added as ImportSpaces() adds a Space's:
// - without a profile (a one-profile import into this Koan profile): in the
//   window's active Space. Only Koan's untouched launch Space
//   (KoanWorkspaceController::IsLaunchSpace()) is renamed, to `space.name`,
//   which is empty unless the user named the source profile;
// - with one ("All profiles", #656): in the Space of that name in Koan
//   profile `container` (the import's target for that source profile,
//   koan/browser/importer/koan_import_targets.h: a Serialize()d user
//   container, empty for Koan's Default), else in a new Space made as
//   ImportSpaces() makes it, in that Koan profile.
// With `real_profiles` (ImportSpaces()), `container` is the target's real
// profile folder instead (empty for Default).
// Returns whether there was a window to write them in.
bool WriteOpenTabs(Profile* target,
                   const importer::ImportedSpace& space,
                   const std::string& container,
                   const RealProfileDirs* real_profiles = nullptr);

// The window sync ids (window_sync::SpaceRecord::id, the same in every
// window) of `profile`'s Spaces by their profile (a Space's container,
// Serialize()d; empty for Koan's Default), in the window ImportSpaces() makes
// Spaces in: what an import's bookmarks belong to in each Koan profile (#656;
// bookmarks per Space, #480). A Space without an id yet (window sync gives
// new Spaces theirs once the window's Spaces update) is left out; so is
// everything without a window or without window sync.
std::map<std::string, std::vector<std::string>> SpaceIdsByProfile(
    Profile* profile);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_IMPORT_H_
