// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_site_storage_restart.h"

#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/lifetime/application_lifetime.h"
#include "chrome/browser/profiles/profile.h"
#include "koan/browser/importer/koan_import_sources.h"
#include "koan/browser/importer/koan_imported_spaces.h"
#include "koan/browser/importer/koan_site_data_import.h"
#include "koan/browser/importer/koan_site_storage_staging.h"

namespace koan::importer {

namespace {

// The profiles (by folder) with storage staged in this run. UI thread.
std::set<base::FilePath>& StagedProfiles() {
  static base::NoDestructor<std::set<base::FilePath>> staged;
  return *staged;
}

// On the thread pool: stages `source_profile_dir`'s storage for the default
// partition of the profile in `profile_dir`. The slot is filled first, the
// manifest written last: a start that finds no manifest ignores the rest.
bool Stage(const base::FilePath& profile_dir,
           const user_data_importer::SourceProfile& source) {
  const std::optional<base::FilePath> source_profile_dir =
      SourceProfileForOwnProfile(source);
  if (!source_profile_dir) {
    return false;
  }
  RemoveStaging(profile_dir);
  const std::string slot = "0";
  const base::FilePath slot_dir = StagingSlotDir(profile_dir, slot);
  if (!base::CreateDirectory(slot_dir) ||
      !CopySiteStorage(*source_profile_dir, slot_dir)) {
    RemoveStaging(profile_dir);
    return false;
  }
  StagedPartition staged{.slot = slot};
  base::FileEnumerator folders(slot_dir, /*recursive=*/false,
                               base::FileEnumerator::DIRECTORIES);
  for (base::FilePath folder = folders.Next(); !folder.empty();
       folder = folders.Next()) {
    staged.folders.push_back(folder.BaseName().AsUTF8Unsafe());
  }
  if (staged.folders.empty() ||
      !WriteStagingManifest(profile_dir, {std::move(staged)})) {
    RemoveStaging(profile_dir);
    return false;
  }
  return true;
}

void StagingDone(base::WeakPtr<Profile> profile,
                 base::FilePath profile_dir,
                 base::OnceCallback<void(bool)> done,
                 bool staged) {
  if (staged) {
    StagedProfiles().insert(profile_dir);
  }
  std::move(done).Run(staged && profile);
}

}  // namespace

std::optional<base::FilePath> SourceProfileForOwnProfile(
    const user_data_importer::SourceProfile& source) {
  if (!IsChromiumProfileSource(source)) {
    return std::nullopt;
  }
  const KnownBrowser* browser = FindBrowser(SearchRoot(), source.source_path);
  const bool all_profiles = IsAllProfilesPath(source.source_path);
  const bool arc = browser && browser->arc_sidebar;
  // As ReadImport() routes (koan_chromium_profile_importer.cc): one profile
  // of another browser goes to Koan's Default.
  if (!browser || !(all_profiles || arc)) {
    return source.source_path;
  }
  // Else each source profile to KoanProfileOf(): Koan's Default is the empty
  // name, which only Arc's main profile has.
  const MainProfile main =
      arc ? MainProfile::kToKoanDefault : MainProfile::kOwnProfile;
  std::vector<ProfileDir> profiles;
  for (ProfileDir& profile : ChromiumProfilesWithData(
           all_profiles ? source.source_path : source.source_path.DirName())) {
    if (all_profiles || profile.path == source.source_path) {
      profiles.push_back(std::move(profile));
    }
  }
  if (!all_profiles && profiles.empty()) {
    profiles.push_back({.path = source.source_path});
  }
  for (const ProfileDir& profile : profiles) {
    if (KoanProfileOf({.dir = profile.path.BaseName().AsUTF8Unsafe(),
                       .name = profile.name},
                      main)
            .empty()) {
      return profile.path;
    }
  }
  return std::nullopt;
}

void StageSiteStorageForRestart(Profile* profile,
                                const user_data_importer::SourceProfile& source,
                                base::OnceCallback<void(bool staged)> done) {
  const base::FilePath profile_dir = profile->GetPath();
  // Which source profile, and a large copy (Cache Storage): on the thread
  // pool. An unfinished staging (no manifest) is ignored and removed at the
  // next start.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&Stage, profile_dir, source),
      base::BindOnce(&StagingDone, profile->GetWeakPtr(), profile_dir,
                     std::move(done)));
}

bool HasStagedSiteStorage(Profile* profile) {
  return StagedProfiles().contains(profile->GetPath());
}

void RestartToFinishImport() {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&chrome::AttemptRestart));
}

}  // namespace koan::importer
