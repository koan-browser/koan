// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_ESSENTIALS_PROFILES_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_ESSENTIALS_PROFILES_H_

#include <string>
#include <string_view>

#include "koan/browser/containers/koan_user_containers.h"

class BrowserView;
class TabStripView;

namespace content {
class WebContents;
}  // namespace content

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace views {
class View;
}  // namespace views

namespace koan {

// Zen's container-specific Essentials (zen.workspaces.separate-essentials,
// on by default; prefs::kWorkspacesSeparateEssentials, #479): every profile
// (a Space's container, #318) has a grid of its own, and the window shows the
// active Space's. Spaces with the same profile share a grid; a Space without
// a profile shows the Essentials of the default one. An Essential keeps the
// partition it had when it was pinned (window sync and session restore keep
// it), so its profile is the one its tab is in. Its grid is that profile's
// if a Space of the window has it, else the default one's
// (containers::EssentialsProfiles).
//
// With real profiles on (features::kKoanRealProfiles, #780, tracker #742),
// a profile is a real Chromium profile, as Arc's Favorites are per profile
// (.agent/notes/upstream/profiles-arc.md, 1.2): one grid per real profile
// (Default's included), the window shows the active Space's profile's, and
// an Essential's grid is its tab's profile's, the profile its WebContents is
// in. Pinning a tab of profile P puts it in P's grid and unpinning keeps it
// P's (nothing moves a tab across profiles: #756). Containers don't count
// then (a Default tab in a container partition is in Default's grid; the
// migration, #757, moves them to their profile).
//
// Zen's limit of 12 is counted per grid (KoanPinnedTabController), a tab
// becomes an Essential only in its own profile's grid while that grid shows
// (Zen's canEssentialBeAdded()), and ⌘1-⌘9 and Ctrl+Tab count only the
// Essentials shown (IsHiddenTab(), koan_spaces.h). Hidden tiles are left out
// of the grid's layout (koan_essentials.h).

// The grids of `browser_view`'s window (KoanWorkspaceController::
// essentials_profiles()): one grid with every Essential when the setting is
// off or the window has no Spaces.
const containers::EssentialsProfiles& GetEssentialsProfiles(
    const BrowserView* browser_view);

// The profile key (containers::EssentialsProfiles) of a Space or tab whose
// container is `container` (Serialize()d, empty for none) and whose real
// profile is `profile` (a folder, empty for Default): with real profiles on,
// `profile`; off, the user container's.
std::string EssentialsProfileKey(std::string_view container,
                                 std::string_view profile);

// The profile key of a tab whose page is `contents`: its real profile's
// folder with real profiles on (empty for Default), else its user
// container's.
std::string EssentialsProfileOf(content::WebContents* contents);

// The grid `tab` is in, as an Essential or as a tab that would become one, in
// the window it is in (empty: the default profile's, and the one grid with
// the setting off).
std::string GetEssentialsGrid(const tabs::TabInterface* tab);

// Whether `tab` shows in its window's sidebar as far as its profile goes:
// false only for an Essential of a grid the window doesn't show.
bool IsEssentialShown(const tabs::TabInterface* tab);

// Whether the Essentials grid's child `tile` (a tab, or a split view of two)
// shows.
bool IsEssentialsTileShown(const views::View* tile);

// Lays `strip`'s Essentials grid out again at once, without animating: the
// tiles of the grid now shown take their places and the others hide, as the
// grid changes with the Space (or the setting).
void SnapEssentialsGrid(TabStripView* strip);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_ESSENTIALS_PROFILES_H_
