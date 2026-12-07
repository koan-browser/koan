// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_import_targets.h"

#include <map>
#include <optional>
#include <utility>

#include "base/files/file_util.h"
#include "base/functional/callback.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/chrome_constants.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/user_data_importer/common/importer_data_types.h"
#include "content/public/browser/storage_partition_config.h"
#include "koan/browser/containers/koan_container_extensions.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/importer/koan_imported_spaces.h"
#include "koan/browser/importer/koan_site_data_import.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_profile_list.h"
#include "koan/browser/profiles/koan_real_profiles.h"

namespace koan::importer {

namespace {

using PreOpenObserver =
    base::RepeatingCallback<void(const base::FilePath& source_profile_dir,
                                 const base::FilePath& storage_dir)>;

PreOpenObserver& PreOpenObserverForTesting() {
  static base::NoDestructor<PreOpenObserver> observer;
  return *observer;
}

// The prefs that hold the user's containers.
PrefService* PrefsOf(Profile* profile) {
  return profile->GetOriginalProfile()->GetPrefs();
}

}  // namespace

ImportTargets::ImportTargets() = default;
ImportTargets::ImportTargets(ImportTargets&&) = default;
ImportTargets& ImportTargets::operator=(ImportTargets&&) = default;
ImportTargets::~ImportTargets() = default;

ImportTargets PlanImportTargets(
    Profile* profile,
    base::span<const std::u16string> koan_profiles) {
  ImportTargets plan;
  const base::ListValue& listed =
      PrefsOf(profile)->GetList(prefs::kUserContainers);
  // The user's list with the Koan profiles planned so far, so their colours
  // follow one another as if added one by one.
  base::ListValue draft = listed.Clone();
  std::map<std::u16string, ImportTarget> by_name;
  for (const std::u16string& koan_profile : koan_profiles) {
    auto [it, first] = by_name.try_emplace(koan_profile);
    ImportTarget& target = it->second;
    if (first) {
      target.koan_profile = koan_profile;
      if (!koan_profile.empty()) {
        if (std::optional<containers::ContainerId> mine =
                containers::FindUserContainer(listed, koan_profile)) {
          target.container = containers::Serialize(*mine);
        } else if (std::optional<containers::UserContainer> added =
                       containers::AddUserContainer(draft, koan_profile)) {
          target.container = containers::Serialize(added->id);
          target.is_new = true;
          plan.new_entries.push_back(draft.back().GetDict().Clone());
        }
      }
      target.storage_dir = StorageDirOf(profile, target.container);
      plan.targets.push_back(target);
    } else {
      plan.targets.push_back(target);
      plan.targets.back().is_new = false;
    }
  }
  return plan;
}

ImportTargets PlanRealProfileTargets(
    base::span<const std::u16string> koan_profiles,
    std::string_view default_dir) {
  ImportTargets plan;
  // By the name as a profile takes it (trimmed), so " Work" and "Work" are
  // one profile.
  std::map<std::u16string, ImportTarget> by_name;
  for (const std::u16string& untrimmed : koan_profiles) {
    const std::u16string koan_profile(
        base::TrimWhitespace(untrimmed, base::TRIM_ALL));
    auto [it, first] = by_name.try_emplace(koan_profile);
    ImportTarget& target = it->second;
    if (!first) {
      plan.targets.push_back(target);
      plan.targets.back().is_new = false;
      continue;
    }
    target.koan_profile = koan_profile;
    if (!koan_profile.empty() &&
        real_profiles::IsValidProfileName(koan_profile)) {
      if (std::optional<real_profiles::KoanProfile> mine =
              real_profiles::FindProfileNamed(koan_profile)) {
        target.profile_dir = mine->dir;
      } else if (std::optional<std::string> dir =
                     real_profiles::NextProfileDirCandidate()) {
        target.profile_dir = *dir;
        target.is_new = true;
      }
    }
    if (target.profile_dir.empty()) {
      target.profile_dir = std::string(default_dir);
    }
    if (target.profile_dir.empty()) {
      target.storage_dir = real_profiles::PathOf(chrome::kInitialProfile);
    } else {
      target.storage_dir = real_profiles::PathOf(target.profile_dir);
    }
    plan.targets.push_back(target);
  }
  return plan;
}

Profile* TargetProfileOf(Profile* host, const ImportTarget& target) {
  if (target.profile_dir.empty()) {
    return host;
  }
  return real_profiles::GetLoadedProfile(target.profile_dir);
}

bool PrepareNewRealProfile(uint16_t items,
                           const base::FilePath& source_profile_dir,
                           const base::FilePath& profile_dir) {
  if (base::PathExists(profile_dir) || !base::CreateDirectory(profile_dir)) {
    return false;
  }
  PrepareNewKoanProfile(items, source_profile_dir, profile_dir);
  return true;
}

void ListNewKoanProfiles(Profile* profile, ImportTargets& targets) {
  if (targets.new_entries.empty()) {
    return;
  }
  ScopedListPrefUpdate update(PrefsOf(profile), prefs::kUserContainers);
  for (base::DictValue& entry : targets.new_entries) {
    const std::string* id = entry.FindString("id");
    const std::string* name = entry.FindString("name");
    if (!id || !name) {
      continue;
    }
    const std::string planned = containers::Serialize(
        {.kind = containers::ContainerKind::kUser, .id = *id});
    if (std::optional<containers::ContainerId> theirs =
            containers::FindUserContainer(update.Get(),
                                          base::UTF8ToUTF16(*name))) {
      for (ImportTarget& target : targets.targets) {
        if (target.container == planned) {
          target.container = containers::Serialize(*theirs);
          target.storage_dir = StorageDirOf(profile, target.container);
          target.is_new = false;
        }
      }
      continue;
    }
    update.Get().Append(std::move(entry));
  }
  targets.new_entries.clear();
}

void TurnOffMissingExtensions(
    Profile* profile,
    const ImportTargets& targets,
    base::span<const std::set<std::string>> installed) {
  std::vector<std::u16string> koan_profiles;
  std::map<std::u16string, std::string> containers;
  for (const ImportTarget& target : targets.targets) {
    // A name a container couldn't take is Koan's Default.
    koan_profiles.push_back(target.container.empty() ? std::u16string()
                                                     : target.koan_profile);
    containers.emplace(target.koan_profile, target.container);
  }
  const std::map<std::u16string, std::set<std::string>> off =
      ExtensionsOffByProfile(koan_profiles, installed);
  if (off.empty()) {
    return;
  }
  ScopedListPrefUpdate update(PrefsOf(profile), prefs::kUserContainers);
  for (const auto& [koan_profile, missing] : off) {
    const std::optional<containers::ContainerId> container =
        containers::Parse(containers.at(koan_profile));
    if (!container || missing.empty()) {
      continue;
    }
    std::set<std::string> now =
        containers::ExtensionsOffIn(update.Get(), *container);
    now.insert(missing.begin(), missing.end());
    containers::SetExtensionsOff(update.Get(), *container, now);
  }
}

base::FilePath StorageDirOf(Profile* profile, const std::string& container) {
  const std::optional<containers::ContainerId> id =
      containers::Parse(container);
  if (!id) {
    return profile->GetPath();
  }
  return profile->GetPath()
      .Append(FILE_PATH_LITERAL("Storage"))
      .Append(FILE_PATH_LITERAL("ext"))
      .AppendASCII(
          containers::PartitionConfigFor(profile, *id).partition_domain())
      .Append(FILE_PATH_LITERAL("def"));
}

content::StoragePartitionConfig PartitionConfigOf(Profile* profile,
                                                  const ImportTarget& target) {
  const std::optional<containers::ContainerId> id =
      containers::Parse(target.container);
  return id ? containers::PartitionConfigFor(profile, *id)
            : content::StoragePartitionConfig::CreateDefault(profile);
}

void PrepareNewKoanProfile(uint16_t items,
                           const base::FilePath& source_profile_dir,
                           const base::FilePath& storage_dir) {
  // The items' pre-open steps, each for its own bit of `items`.
  // Site storage (#644): Local Storage, IndexedDB, service workers...
  if ((items & user_data_importer::COOKIES) &&
      !CopySiteStorage(source_profile_dir, storage_dir)) {
    LOG(WARNING) << "Koan import: some site storage not copied";
  }
  if (const PreOpenObserver& observer = PreOpenObserverForTesting()) {
    observer.Run(source_profile_dir, storage_dir);
  }
}

void SetPreOpenObserverForTesting(PreOpenObserver observer) {
  PreOpenObserverForTesting() = std::move(observer);
}

}  // namespace koan::importer
