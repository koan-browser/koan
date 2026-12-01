// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_PROFILE_REPLACE_H_
#define KOAN_BROWSER_IMPORTER_KOAN_PROFILE_REPLACE_H_

#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "base/time/time.h"
#include "base/values.h"

// "Replace with Helium's data" (#655): everything the user did in Koan since
// switching is replaced, not merged. Koan's profile folder is in use while
// Koan runs, so the replace is staged and swapped in at the next start,
// before the profile loads, as #661's site storage is
// (koan_site_storage_staging.h), but for the whole folder:
// - Before the restart, a new profile folder is staged beside the profile's
//   ("<profile>.koan-replace"): Koan's own settings (KeptPreferences()) and
//   the source's site storage, nothing else. Then the manifest, last.
// - At the next start (ApplyStagedProfileReplace()), the profile's folder is
//   moved aside as "<profile>.replaced-<date>" and the staged one takes its
//   place; all or nothing. The fresh profile then imports the rest from the
//   source (the welcome's one-click import, koan.import.replace_pending).
// - The replaced folder is kept until that import has succeeded
//   (MarkProfileReplaceDone()) and Koan has started once more; then it is
//   deleted (TakeReplacedProfilesToDelete()).
//
// Blocking file IO, at startup before the profile loads or on the thread
// pool. Pure: unit-tested in //koan/test:koan_unittests.
namespace koan::importer {

// The staged profile folder of `profile` (a folder name in "User Data", e.g.
// "Default").
base::FilePath StagedProfileDir(const base::FilePath& user_data_dir,
                                std::string_view profile);

// Koan's own settings in a profile's Preferences (`prefs`, the file's
// dictionary): every "koan" pref but the ones that are the user's data
// (Spaces, folders, profiles, routes, the session...), which the replace
// replaces. Nothing of Chromium's: the import brings the source's.
base::DictValue KeptPreferences(const base::DictValue& prefs);

// Writes the manifest, last, once StagedProfileDir() is filled: until it is
// there, a start ignores (and removes) the staging. False if it can't be
// written, or `profile` isn't a plain folder name.
bool WriteProfileReplaceManifest(const base::FilePath& user_data_dir,
                                 std::string_view profile);

// "Restore my previous Koan data" (#655): when the import after a replace
// fails or doesn't finish, the folder it replaced comes back at the next
// start, with the same all-or-nothing swap; the fresh profile is kept beside
// it, done, and goes at the start after. Writes the manifest for `profile`'s
// last replaced folder that isn't done; false if there is none (or it is
// gone), or the manifest can't be written.
bool WriteProfileRestoreManifest(const base::FilePath& user_data_dir,
                                 std::string_view profile);

// Whether a replace or a restore is staged (a manifest).
bool HasProfileReplaceManifest(const base::FilePath& user_data_dir);

// Removes a staged replace of `profile`, manifest and all.
void RemoveProfileReplaceStaging(const base::FilePath& user_data_dir,
                                 std::string_view profile);

enum class ApplyReplaceResult {
  // Nothing staged.
  kNothingStaged,
  // The staged folder is the profile's now; the old one is kept beside it.
  kApplied,
  // The swap failed (or the manifest was invalid): the profile is as it was,
  // and TakeProfileReplaceFailure() says so once.
  kFailed,
};

// At startup, before any profile loads: swaps in a staged replace, keeping
// the profile's own folder as "<profile>.replaced-<date of `now`>"
// (recorded); or, for a staged restore, swaps the replaced folder back,
// keeping the fresh profile the same way, as done. The manifest is removed
// either way, so a failure isn't tried at every start.
ApplyReplaceResult ApplyStagedProfileReplace(
    const base::FilePath& user_data_dir,
    base::Time now);

// Once the fresh profile has imported the rest: the folders replaced before
// may go at the next start.
void MarkProfileReplaceDone(const base::FilePath& user_data_dir);

// At startup: the replaced folders whose replace is done, for the caller to
// delete; their record is removed. Empty while a replace isn't done.
std::vector<base::FilePath> TakeReplacedProfilesToDelete(
    const base::FilePath& user_data_dir);

// Whether the last start's swap failed; true once, for the user to be told.
bool TakeProfileReplaceFailure(const base::FilePath& user_data_dir);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_PROFILE_REPLACE_H_
