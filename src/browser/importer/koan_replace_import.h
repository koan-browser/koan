// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_REPLACE_IMPORT_H_
#define KOAN_BROWSER_IMPORTER_KOAN_REPLACE_IMPORT_H_

#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback_forward.h"
#include "components/user_data_importer/common/importer_data_types.h"

class Profile;

// "Replace with Helium's data" (#655), the browser's side of
// koan_profile_replace.h. Re-importing replaces Koan's data; it doesn't
// merge (maintainer, 2026-11-30):
// 1. After the user confirms and the source has quit, StageProfileReplace()
//    stages a fresh profile folder: Koan's own settings, the source's site
//    storage, and koan.import.replace_pending. Then Koan restarts.
// 2. At the start, before the profile loads, the staged folder takes the
//    profile's place (ApplyProfileReplaceAtStartup()).
// 3. The fresh profile shows the welcome's import, by itself
//    (KoanWelcomeMode::kReplaceImport): the fresh-onboarding path, the most
//    tested one. Once it has succeeded, FinishProfileReplace(); the replaced
//    folder goes at the next start.
// With Koan's real profiles (#758), each listed Koan profile's folder is
// replaced the same way, in the same swap: a fresh one with the site storage
// of the source profile of its name, which the import then fills again;
// "Restore my previous Koan data" brings them all back.
namespace koan::importer {

// On the UI thread: stages the replace of `profile`'s data with `source`'s
// (above), replacing a replace staged before, then runs `done` with whether
// it was staged. File IO on the thread pool; read-only on the source.
void StageProfileReplace(Profile* profile,
                         const user_data_importer::SourceProfile& source,
                         base::OnceCallback<void(bool staged)> done);

// On the UI thread, once the replace's import has succeeded: the profile no
// longer waits for it, and the folder it replaced may go at the next start.
void FinishProfileReplace(Profile* profile);

// On the UI thread, when the replace's import failed or didn't finish:
// "Restore my previous Koan data" stages the folder the replace kept to come
// back at the next start (koan_profile_replace.h), then runs `done` with
// whether it could. The caller restarts Koan.
void StageProfileRestore(Profile* profile,
                         base::OnceCallback<void(bool staged)> done);

// At startup, before any profile loads (blocking; koan_import_main_parts.h):
// swaps in a staged replace, and returns the folders of replaces that are
// done, for the caller to delete in the background.
std::vector<base::FilePath> ApplyProfileReplaceAtStartup(
    const base::FilePath& user_data_dir);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_REPLACE_IMPORT_H_
