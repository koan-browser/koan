// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_replace_import.h"

#include <optional>
#include <string>
#include <utility>

#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"
#include "koan/browser/importer/koan_import_sources.h"
#include "koan/browser/importer/koan_profile_replace.h"
#include "koan/browser/importer/koan_site_data_import.h"
#include "koan/browser/importer/koan_site_storage_restart.h"
#include "koan/browser/koan_prefs.h"

namespace koan::importer {

namespace {

// On the thread pool: the staged folder, with `preferences` as its
// Preferences file and, from `site_storage_source` (empty for none), the
// site storage of Koan's own profile. The manifest last.
bool Stage(base::FilePath user_data_dir,
           std::string profile,
           std::string preferences,
           user_data_importer::SourceProfile source) {
  RemoveProfileReplaceStaging(user_data_dir, profile);
  const base::FilePath staged = StagedProfileDir(user_data_dir, profile);
  if (!base::CreateDirectory(staged) ||
      !base::ImportantFileWriter::WriteFileAtomically(
          staged.AppendASCII("Preferences"), preferences)) {
    RemoveProfileReplaceStaging(user_data_dir, profile);
    return false;
  }
  // Nothing has the folder open: the storage of the source profile that
  // goes into Koan's own (#661's mapping) goes straight into it (#653's
  // copy; the folders the source's Chromium version allows). "All profiles"
  // fills a Koan profile of its own for each, as the import makes it.
  const std::optional<base::FilePath> site_storage_source =
      SourceProfileForOwnProfile(source);
  if (site_storage_source && !CopySiteStorage(*site_storage_source, staged)) {
    LOG(WARNING) << "Koan replace: site storage not staged; cookies only";
  }
  if (!WriteProfileReplaceManifest(user_data_dir, profile)) {
    RemoveProfileReplaceStaging(user_data_dir, profile);
    return false;
  }
  return true;
}

}  // namespace

void StageProfileReplace(Profile* profile,
                         const user_data_importer::SourceProfile& source,
                         base::OnceCallback<void(bool staged)> done) {
  // Koan's own settings stay; the fresh profile imports the rest by itself,
  // without the welcome's other steps.
  base::DictValue preferences = KeptPreferences(
      profile->GetPrefs()->GetPreferenceValues(PrefService::EXCLUDE_DEFAULTS));
  preferences.SetByDottedPath(prefs::kImportReplacePending, true);
  preferences.SetByDottedPath(prefs::kWelcomeScreenSeen, true);
  preferences.SetByDottedPath(prefs::kImportSource, SavedImportSource(source));
  std::optional<std::string> json = base::WriteJson(preferences);
  if (!json) {
    std::move(done).Run(false);
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::BLOCK_SHUTDOWN},
      base::BindOnce(&Stage, profile->GetPath().DirName(),
                     profile->GetPath().BaseName().AsUTF8Unsafe(),
                     std::move(*json), source),
      std::move(done));
}

void StageProfileRestore(Profile* profile,
                         base::OnceCallback<void(bool staged)> done) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::BLOCK_SHUTDOWN},
      base::BindOnce(
          [](base::FilePath user_data_dir, std::string profile) {
            return WriteProfileRestoreManifest(user_data_dir, profile);
          },
          profile->GetPath().DirName(),
          profile->GetPath().BaseName().AsUTF8Unsafe()),
      std::move(done));
}

void FinishProfileReplace(Profile* profile) {
  profile->GetPrefs()->SetBoolean(prefs::kImportReplacePending, false);
  profile->GetPrefs()->SetBoolean(prefs::kImportReplaceStarted, false);
  base::ThreadPool::PostTask(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
       base::TaskShutdownBehavior::BLOCK_SHUTDOWN},
      base::BindOnce(&MarkProfileReplaceDone, profile->GetPath().DirName()));
}

std::vector<base::FilePath> ApplyProfileReplaceAtStartup(
    const base::FilePath& user_data_dir) {
  std::vector<base::FilePath> done =
      TakeReplacedProfilesToDelete(user_data_dir);
  switch (ApplyStagedProfileReplace(user_data_dir, base::Time::Now())) {
    case ApplyReplaceResult::kNothingStaged:
      break;
    case ApplyReplaceResult::kApplied:
      VLOG(1) << "Koan replace: the staged profile swapped in";
      break;
    case ApplyReplaceResult::kFailed:
      LOG(ERROR) << "Koan replace: the swap failed; the profile is as it was";
      break;
  }
  return done;
}

}  // namespace koan::importer
