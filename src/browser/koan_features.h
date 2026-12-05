// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_FEATURES_H_
#define KOAN_BROWSER_KOAN_FEATURES_H_

#include "base/feature_list.h"

namespace koan::features {

// Vertical tabs on by default, with Zen-style sidebar styling.
BASE_DECLARE_FEATURE(kKoanSidebar);

// Compact mode (auto-hiding sidebar and toolbar) is available.
BASE_DECLARE_FEATURE(kKoanCompactMode);

// Expanding and collapsing the sidebar lays the page out once and clips it
// on every platform, not just where upstream does (Linux, Windows): macOS
// resizes the page on every animation frame, which flickers.
BASE_DECLARE_FEATURE(kKoanSidebarSingleReflow);

// Workspaces (tab groups shown one at a time) with a switcher in the sidebar.
BASE_DECLARE_FEATURE(kKoanWorkspaces);

// Glance: a modifier+click previews a link in a floating card, like Zen.
BASE_DECLARE_FEATURE(kKoanGlance);

// Restored background tabs (session restore, reopened windows) load when
// first shown instead of all at startup, like Zen. Read in the browser
// process only.
BASE_DECLARE_FEATURE(kKoanRestoreTabsOnDemand);
// Command palette: Zen's actions as suggestions of the URL bar.
BASE_DECLARE_FEATURE(kKoanCommandPalette);
// Zen's pinned tabs and Essentials: pinned URL with reset, edit and replace,
// pinned tabs that stay in their Space, Zen's close behaviour, unloading,
// custom labels and icons.
BASE_DECLARE_FEATURE(kKoanPinnedTabs);

// Zen's URL bar: behaviour setting, replace-new-tab and the copy-URL pill
// button.
BASE_DECLARE_FEATURE(kKoanUrlBar);

BASE_DECLARE_FEATURE(kKoanLibrary);
// Zen's tab folders at the top of each Space in the sidebar.
BASE_DECLARE_FEATURE(kKoanFolders);

// Zen's smaller pieces: the media controller in the sidebar, the download
// animation, dragging the window from the top of the page, and the welcome
// screen on first run.
BASE_DECLARE_FEATURE(kKoanMediaControls);
BASE_DECLARE_FEATURE(kKoanDownloadAnimation);
BASE_DECLARE_FEATURE(kKoanWindowDrag);
BASE_DECLARE_FEATURE(kKoanWelcome);

// Koan's blank new tab page, like Zen's, instead of Chromium's.
BASE_DECLARE_FEATURE(kKoanNewTab);

// Extensions turned off per Space profile (#473): the Space menu's
// Extensions... and the hooks that keep them out of the profile's pages
// (koan_container_extensions.h). Off, every extension is on everywhere.
BASE_DECLARE_FEATURE(kKoanSpaceExtensions);

// Manifest V2 extensions install and run, as in Helium and ungoogled-chromium
// (#643): upstream's MV2 deprecation doesn't block, disable or flag them
// (the patches to extensions/browser/manifest_v2_util.cc and
// extensions/common/extension.cc). Off, upstream's deprecation applies again.
// Read in every process that parses manifests.
BASE_DECLARE_FEATURE(kKoanManifestV2Extensions);

// uBlock Origin, built in: installed into every profile that doesn't have it
// yet (koan/browser/ublock/koan_ublock_installer.h). Off, Koan installs it
// nowhere new and leaves the copies profiles have alone.
BASE_DECLARE_FEATURE(kKoanBuiltInUBlockOrigin);

// Real Chromium profiles for Koan's profiles (#749, tracker #742): each Koan
// profile is a profile of its own ("User Data/Profile N", hidden from
// Chromium's profile UI), every one loads at startup, and a Space stores the
// profile it uses (koan/browser/profiles/koan_real_profiles.h). Off by
// default until #742 is done; off, Koan's profiles are containers (#318).
BASE_DECLARE_FEATURE(kKoanRealProfiles);

bool IsSidebarEnabled();
bool IsCompactModeEnabled();
bool IsSidebarSingleReflowEnabled();
bool IsWorkspacesEnabled();
bool IsGlanceEnabled();
bool IsRestoreTabsOnDemandEnabled();
bool IsCommandPaletteEnabled();
bool IsUrlBarEnabled();
bool IsPinnedTabsEnabled();
bool IsLibraryEnabled();
bool IsMediaControlsEnabled();
bool IsDownloadAnimationEnabled();
bool IsWindowDragEnabled();
bool IsWelcomeEnabled();
bool IsFoldersEnabled();
bool IsNewTabEnabled();
bool AreManifestV2ExtensionsAllowed();
bool IsBuiltInUBlockOriginEnabled();
bool IsRealProfilesEnabled();

// Whether a click with these modifiers opens Glance: Glance is on and the
// renderer's trigger modifier (koan/common/koan_glance_trigger.h, Alt by
// default) is the only one held. Read by the blink navigation-policy hook
// (renderer process only, see kKoanGlance's users).
bool IsGlanceActivationClick(bool ctrl, bool shift, bool alt, bool meta);

}  // namespace koan::features

#endif  // KOAN_BROWSER_KOAN_FEATURES_H_
