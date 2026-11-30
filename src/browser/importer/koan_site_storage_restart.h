// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_SITE_STORAGE_RESTART_H_
#define KOAN_BROWSER_IMPORTER_KOAN_SITE_STORAGE_RESTART_H_

#include <optional>

#include "base/files/file_path.h"
#include "base/functional/callback_forward.h"
#include "components/user_data_importer/common/importer_data_types.h"

class Profile;

// Site storage into Koan's own, open profile (#661): an import brings the
// cookies at once (koan_site_data_import.h), but a profile's default storage
// partition is always open, so its Local Storage, IndexedDB, service workers
// and storage buckets can only be swapped in at the next start. This stages
// them in the profile's folder (koan_site_storage_staging.h), and Koan's
// startup (koan_import_main_parts.h) swaps them in before the profile loads.
//
// When to do it is the caller's choice, never the import's: the welcome's
// one-click import on first run (#648), where Koan's own storage holds
// nothing of the user's yet and Koan then restarts by itself, and "Replace
// with <browser>'s data" (#655), after its confirmation. A normal import into
// a profile the user has been using keeps the cookies only.
namespace koan::importer {

// Blocking (reads the source's Local State): the source profile folder
// whose site storage goes into Koan's own profile (Koan's Default) on an
// import from `source`, by the import's one mapping (#656: KoanProfileOf(),
// koan_import_targets.h): one profile of a browser other than Arc; Arc's main
// profile; for "All profiles" of another browser none (each of its profiles
// has a Koan profile of its own, which the import fills before it opens).
std::optional<base::FilePath> SourceProfileForOwnProfile(
    const user_data_importer::SourceProfile& source);

// On the UI thread: stages the site storage of `source`'s profile that goes
// into Koan's own profile (SourceProfileForOwnProfile()) in `profile`'s
// folder, replacing anything staged before, to be swapped in at the next
// start. Copies on the thread pool (CopySiteStorage(): the folders the
// source's Chromium version allows; read-only on the source), then runs
// `done` with whether anything was staged. Call it once the import has
// ended (the source browser has quit).
void StageSiteStorageForRestart(Profile* profile,
                                const user_data_importer::SourceProfile& source,
                                base::OnceCallback<void(bool staged)> done);

// Whether StageSiteStorageForRestart() staged anything for `profile` in this
// run, so a restart is needed to finish the import. No file IO.
bool HasStagedSiteStorage(Profile* profile);

// Restarts Koan (chrome::AttemptRestart(), from a task posted now, so the
// caller's work finishes first); the next start swaps in what was staged.
void RestartToFinishImport();

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_SITE_STORAGE_RESTART_H_
