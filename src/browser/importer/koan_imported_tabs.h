// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_IMPORTED_TABS_H_
#define KOAN_BROWSER_IMPORTER_KOAN_IMPORTED_TABS_H_

#include <memory>
#include <optional>
#include <vector>

#include "base/files/file_path.h"
#include "components/sessions/core/session_id.h"
#include "koan/browser/importer/koan_imported_spaces.h"

namespace sessions {
struct SessionWindow;
}  // namespace sessions

// The "Open tabs" import (#646): the windows and tabs another Chromium-based
// browser (Helium, Chrome...) had open when it last quit, from its profile's
// session file (Sessions/Session_*, read with upstream's components/sessions),
// as the open tabs of that profile's Space in Koan's import plan
// (koan_imported_spaces.h). Arc keeps its own sidebar file instead
// (ParseArcSpaces()).
namespace koan::importer {

// Adds the tabs of `windows` (a last session's normal windows, as upstream's
// RestoreSessionFromCommands() makes them) to `space`. The window that was
// active (`active_window`; else the first) comes first:
// - its pinned tabs become the Space's pinned tabs (ImportedSpace::items),
//   in order;
// - each tab group becomes a folder (Zen's folders hold pinned tabs: Koan
//   has no other kind of group in a Space), with the group's title and
//   collapsed state, after the pinned tabs, in the groups' order;
// - its other tabs become the Space's open tabs (ImportedSpace::tabs), in
//   order;
// - its selected tab stays selected (ImportedItem::selected).
// Every other window becomes a folder "Window <n>" (n from 2) after those,
// with its pinned tabs, then its groups as folders and its other tabs in
// order: Koan shows one window's Spaces in every window (Zen's window sync),
// so a second window would only repeat the first. A pinned tab already
// imported from an earlier window (a browser that shows its pinned tabs in
// every window) comes once.
// Each tab keeps its back/forward history (ImportedItem::navigations) and is
// left out when its current page is one Koan doesn't import (a new tab page,
// chrome://, an extension's page). Popups, apps and DevTools windows are left
// out.
void AddOpenTabs(
    const std::vector<std::unique_ptr<sessions::SessionWindow>>& windows,
    SessionID active_window,
    ImportedSpace& space);

// Reads the last session of one source profile, the Chromium profile in
// `source_profile_dir` (blocking), as AddOpenTabs() makes it: an
// ImportedSpace with only its items and tabs set, for the caller to name and
// give its profile (one per source profile, never merged with another's;
// #656). Read-only on the profile: its session files are copied to a
// temporary folder first, since upstream's reader tidies the folder it reads.
// A session written only encrypted (upstream's "Encrypted Sessions") isn't
// read. Runs on a thread with a SingleThreadTaskRunner, which upstream's
// reader asks for. Nothing if there is no session.
std::optional<ImportedSpace> ReadOpenTabs(
    const base::FilePath& source_profile_dir);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_IMPORTED_TABS_H_
