// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_site_storage_restart.h"

#include <map>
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
#include "koan/browser/profiles/koan_real_profiles.h"

namespace koan::importer {

namespace {

// The profiles (by folder) with storage staged in this run. UI thread.
std::set<base::FilePath>& StagedProfiles() {
  static base::NoDestructor<std::set<base::FilePath>> staged;
  return *staged;
}

using SiteStorageTargets =
    std::vector<std::pair<base::FilePath, base::FilePath>>;

// SetSiteStorageTargetsForRestart()'s, by the host's folder. UI thread.
std::map<base::FilePath, SiteStorageTargets>& TargetsForRestart() {
  static base::NoDestructor<std::map<base::FilePath, SiteStorageTargets>>
      targets;
  return *targets;
}

// On the thread pool: stages `source_profile_dir`'s storage for the default
// partition of the profile in `profile_dir`. The slot is filled first, the
// manifest written last: a start that finds no manifest ignores the rest.
bool StageInto(const base::FilePath& profile_dir,
               const base::FilePath& source_profile_dir) {
  RemoveStaging(profile_dir);
  const std::string slot = "0";
  const base::FilePath slot_dir = StagingSlotDir(profile_dir, slot);
  if (!base::CreateDirectory(slot_dir) ||
      !CopySiteStorage(source_profile_dir, slot_dir)) {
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

// On the thread pool: stages each of `targets` (source profile folder, Koan
// profile folder), or without them, the source profile of `source` that
// goes into Koan's own profile, in `profile_dir`. Whether anything was
// staged.
bool Stage(const base::FilePath& profile_dir,
           const user_data_importer::SourceProfile& source,
           const std::optional<SiteStorageTargets>& targets) {
  if (targets) {
    bool staged = false;
    for (const auto& [source_profile_dir, target_dir] : *targets) {
      staged |= StageInto(target_dir, source_profile_dir);
    }
    return staged;
  }
  const std::optional<base::FilePath> source_profile_dir =
      SourceProfileForOwnProfile(source);
  return source_profile_dir && StageInto(profile_dir, *source_profile_dir);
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

std::vector<std::pair<std::u16string, base::FilePath>>
SourceProfilesByKoanProfile(const user_data_importer::SourceProfile& source) {
  std::vector<std::pair<std::u16string, base::FilePath>> profiles;
  if (!IsChromiumProfileSource(source)) {
    return profiles;
  }
  const KnownBrowser* browser = FindBrowser(SearchRoot(), source.source_path);
  const bool all_profiles = IsAllProfilesPath(source.source_path);
  const bool arc = browser && browser->arc_sidebar;
  // As ReadImport() routes (koan_chromium_profile_importer.cc): one profile
  // of another browser goes to Koan's Default.
  if (!browser || !(all_profiles || arc)) {
    profiles.emplace_back(std::u16string(), source.source_path);
    return profiles;
  }
  // Else each source profile to KoanProfileOf(): Koan's Default is the empty
  // name, which only Arc's main profile has, and with real profiles (#758)
  // every browser's.
  const MainProfile main = arc || real_profiles::IsEnabled()
                               ? MainProfile::kToKoanDefault
                               : MainProfile::kOwnProfile;
  std::vector<ProfileDir> dirs;
  for (ProfileDir& profile : ChromiumProfilesWithData(
           all_profiles ? source.source_path : source.source_path.DirName())) {
    if (all_profiles || profile.path == source.source_path) {
      dirs.push_back(std::move(profile));
    }
  }
  if (!all_profiles && dirs.empty()) {
    dirs.push_back({.path = source.source_path});
  }
  for (const ProfileDir& profile : dirs) {
    profiles.emplace_back(
        KoanProfileOf({.dir = profile.path.BaseName().AsUTF8Unsafe(),
                       .name = profile.name},
                      main),
        profile.path);
  }
  return profiles;
}

std::optional<base::FilePath> SourceProfileForOwnProfile(
    const user_data_importer::SourceProfile& source) {
  for (auto& [koan_profile, path] : SourceProfilesByKoanProfile(source)) {
    if (koan_profile.empty()) {
      return std::move(path);
    }
  }
  return std::nullopt;
}

void SetSiteStorageTargetsForRestart(Profile* host,
                                     SiteStorageTargets targets) {
  TargetsForRestart()[host->GetPath()] = std::move(targets);
}

void StageSiteStorageForRestart(Profile* profile,
                                const user_data_importer::SourceProfile& source,
                                base::OnceCallback<void(bool staged)> done) {
  const base::FilePath profile_dir = profile->GetPath();
  std::optional<SiteStorageTargets> targets;
  if (real_profiles::IsEnabled()) {
    if (auto it = TargetsForRestart().find(profile_dir);
        it != TargetsForRestart().end()) {
      targets = std::move(it->second);
      TargetsForRestart().erase(it);
    }
  }
  // Which source profile, and a large copy (Cache Storage): on the thread
  // pool. An unfinished staging (no manifest) is ignored and removed at the
  // next start.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&Stage, profile_dir, source, std::move(targets)),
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
