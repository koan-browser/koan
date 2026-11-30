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
#include "components/user_data_importer/common/importer_url_row.h"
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
// RestoreSessionFromCommands() makes them) to `space`, the window that was
// active (`active_window`; else the first) first, then the others in order:
// - their pinned tabs become the Space's pinned tabs (ImportedSpace::items),
//   in order, a pinned tab already there (a browser that shows its pinned
//   tabs in every window: Helium) once;
// - each tab group becomes a folder after them, with the group's title and
//   collapsed state, its tabs pinned in it (Zen's folders hold pinned tabs:
//   Koan has no other kind of group in a Space);
// - every window's other tabs become the Space's open tabs
//   (ImportedSpace::tabs), ordinary tabs in order: Koan shows the same
//   Spaces in every window (Zen's window sync), so a window is no group of
//   its own;
// - the active window's selected tab stays selected (ImportedItem::selected).
// Each tab keeps its back/forward history (ImportedItem::navigations) and is
// left out when its current page is one Koan doesn't import (a new tab page,
// chrome://, an extension's page). Popups, apps and DevTools windows are left
// out.
void AddOpenTabs(
    const std::vector<std::unique_ptr<sessions::SessionWindow>>& windows,
    SessionID active_window,
    ImportedSpace& space);

// Gives the tabs of `space` whose session entry has no title the title the
// same profile's `history` (its History file, ReadHistory()) has for that
// page (#698). Chromium saves a navigation in the session when it commits,
// before its page has a title, and often not again (koan_session_titles.h),
// so most imported tabs would show their URL until they load.
void FillMissingTitles(
    const std::vector<user_data_importer::ImporterURLRow>& history,
    ImportedSpace& space);

// Reads the last session of one source profile, the Chromium profile in
// `source_profile_dir` (blocking), as AddOpenTabs() makes it: an
// ImportedSpace with only its items and tabs set, for the caller to name and
// give its profile (one per source profile, never merged with another's;
// #656). Read-only on the profile: its session files are copied to a
// temporary folder first, since upstream's reader tidies the folder it reads.
// A session written only encrypted (upstream's "Encrypted Sessions") isn't
// read. Runs on a thread with a SingleThreadTaskRunner, which upstream's
// reader asks for. Titles the session lacks come from the profile's history
// (FillMissingTitles()). Nothing if there is no session.
std::optional<ImportedSpace> ReadOpenTabs(
    const base::FilePath& source_profile_dir);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_IMPORTED_TABS_H_
