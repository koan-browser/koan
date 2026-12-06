// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_replace_import.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"
#include "koan/browser/importer/koan_import_sources.h"
#include "koan/browser/importer/koan_profile_replace.h"
#include "koan/browser/importer/koan_site_data_import.h"
#include "koan/browser/importer/koan_site_storage_restart.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_real_profiles.h"

namespace koan::importer {

namespace {

// One of Koan's real profiles a replace replaces too (#758): its folder and
// name.
struct OtherProfile {
  std::string dir;
  std::u16string name;
};

// With real profiles, the profile folders of `profile` (the host's).
std::vector<OtherProfile> OtherProfilesOf(Profile* profile) {
  std::vector<OtherProfile> others;
  if (!real_profiles::IsEnabled() ||
      profile != real_profiles::GetHostProfile()) {
    return others;
  }
  for (const real_profiles::KoanProfile& listed :
       real_profiles::GetProfiles()) {
    others.push_back(
        {.dir = listed.dir, .name = base::UTF8ToUTF16(listed.name)});
  }
  return others;
}

std::vector<std::string> DirsOf(const std::vector<OtherProfile>& others) {
  std::vector<std::string> dirs;
  for (const OtherProfile& other : others) {
    dirs.push_back(other.dir);
  }
  return dirs;
}

// On the thread pool: the staged folder, with `preferences` as its
// Preferences file and, from `site_storage_source` (empty for none), the
// site storage of Koan's own profile; with real profiles a fresh folder for
// each of `others`, with the site storage of the source profile of its name.
// The manifest last.
bool Stage(base::FilePath user_data_dir,
           std::string profile,
           std::string preferences,
           user_data_importer::SourceProfile source,
           std::vector<OtherProfile> others) {
  const std::vector<std::string> other_dirs = DirsOf(others);
  RemoveProfileReplaceStaging(user_data_dir, profile, other_dirs);
  const base::FilePath staged = StagedProfileDir(user_data_dir, profile);
  if (!base::CreateDirectory(staged) ||
      !base::ImportantFileWriter::WriteFileAtomically(
          staged.AppendASCII("Preferences"), preferences)) {
    RemoveProfileReplaceStaging(user_data_dir, profile, other_dirs);
    return false;
  }
  // Nothing has the folder open: the storage of the source profile that
  // goes into Koan's own (#661's mapping) goes straight into it (#653's
  // copy; the folders the source's Chromium version allows). "All profiles"
  // fills a Koan profile of its own for each, as the import makes it (with
  // real profiles, the listed ones' here too).
  const std::vector<std::pair<std::u16string, base::FilePath>> sources =
      SourceProfilesByKoanProfile(source);
  // The source profile whose data goes to the Koan profile `name` (empty for
  // Koan's own), if any.
  const auto source_of =
      [&](const std::u16string& name) -> std::optional<base::FilePath> {
    for (const auto& [koan_profile, path] : sources) {
      if (koan_profile == name) {
        return path;
      }
    }
    return std::nullopt;
  };
  const std::optional<base::FilePath> site_storage_source =
      source_of(std::u16string());
  if (site_storage_source && !CopySiteStorage(*site_storage_source, staged)) {
    LOG(WARNING) << "Koan replace: site storage not staged; cookies only";
  }
  // Each Koan profile starts empty too; the import fills it again.
  for (const OtherProfile& other : others) {
    const base::FilePath other_staged =
        StagedProfileDir(user_data_dir, other.dir);
    if (!base::CreateDirectory(other_staged)) {
      RemoveProfileReplaceStaging(user_data_dir, profile, other_dirs);
      return false;
    }
    if (const std::optional<base::FilePath> other_source =
            source_of(other.name);
        other_source && !CopySiteStorage(*other_source, other_staged)) {
      LOG(WARNING) << "Koan replace: " << other.dir
                   << "'s site storage not staged; cookies only";
    }
  }
  if (!WriteProfileReplaceManifest(user_data_dir, profile, other_dirs)) {
    RemoveProfileReplaceStaging(user_data_dir, profile, other_dirs);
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
                     std::move(*json), source, OtherProfilesOf(profile)),
      std::move(done));
}

void StageProfileRestore(Profile* profile,
                         base::OnceCallback<void(bool staged)> done) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::BLOCK_SHUTDOWN},
      base::BindOnce(
          [](base::FilePath user_data_dir, std::string profile,
             std::vector<std::string> others) {
            return WriteProfileRestoreManifest(user_data_dir, profile, others);
          },
          profile->GetPath().DirName(),
          profile->GetPath().BaseName().AsUTF8Unsafe(),
          DirsOf(OtherProfilesOf(profile))),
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
