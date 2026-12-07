// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/profiles/koan_profile_migration.h"

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/barrier_closure.h"
#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/task/thread_pool.h"
#include "base/timer/timer.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/nuke_profile_directory_utils.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_init_params.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_avatar_icon_util.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/sessions/exit_type_service.h"
#include "chrome/common/chrome_constants.h"
#include "chrome/common/chrome_paths_internal.h"
#include "chrome/common/chrome_switches.h"
#include "components/bookmarks/common/bookmark_constants.h"
#include "components/history/core/browser/history_backend.h"
#include "components/history/core/browser/history_database.h"
#include "components/history/core/browser/history_db_task.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/password_manager/core/browser/password_manager_constants.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/webdata/common/webdata_constants.h"
#include "extensions/browser/disable_reason.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_registry_observer.h"
#include "extensions/common/extension.h"
#include "koan/browser/containers/koan_history_profiles.h"
#include "koan/browser/importer/koan_extension_import.h"
#include "koan/browser/importer/koan_imported_extensions.h"
#include "koan/browser/importer/koan_install_tabs.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_profile_list.h"
#include "koan/browser/profiles/koan_profile_migration_files.h"
#include "koan/browser/profiles/koan_profile_proxy_setting.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ublock/koan_ublock_ids.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"

namespace koan::real_profiles {

namespace {

using migration::ContainerProfiles;
using migration::Entry;
using migration::Journal;
using migration::Stage;

// The host's Preferences are read whole; a bigger one isn't Koan's.
constexpr size_t kMaxPreferencesBytes = 64 * 1024 * 1024;

// How long step 2 waits for Koan's uBlock Origin to be installed in a new
// profile (about a second, koan_ublock_installer.h) to turn it off there.
constexpr base::TimeDelta kUBlockInstallTimeout = base::Seconds(60);

// The extension import's name for where the extensions came from (its
// summary isn't shown for the migration).
constexpr char kSourceName[] = "Koan";

std::optional<size_t> g_stop_after_moves;
std::optional<size_t> g_fail_move;

PrefService* LocalState() {
  return g_browser_process->local_state();
}

const base::DictValue& MigrationPref() {
  return LocalState()->GetDict(prefs::kProfileMigration);
}

// Passwords, autofill and bookmarks: the host's, copied into each profile.
std::vector<migration::SharedFile> SharedFiles() {
  using Kind = migration::SharedFile::Kind;
  return {
      {password_manager::kLoginDataForProfileFileName, Kind::kDatabase},
      {kWebDataFilename, Kind::kWebData},
      {bookmarks::kLocalOrSyncableBookmarksFileName, Kind::kFile},
  };
}

// The extensions whose storage the migration copies into `entry`'s profile:
// those it installs there, and Koan's uBlock Origin when it is on there (a
// new profile installs its own, which then has the host's settings).
std::vector<std::string> StorageIdsOf(const Entry& entry) {
  std::vector<std::string> ids = entry.extensions;
  if (entry.ublock_on) {
    ids.push_back(kUBlockOriginId);
  }
  return ids;
}

base::FilePath CacheOf(const base::FilePath& dir) {
  base::FilePath cache;
  chrome::GetUserCacheDirectory(dir, &cache);
  return cache;
}

// A free folder for a new profile, as ProfileManager picks one
// (real_profiles::NextProfileDirCandidate()), never one with a folder (a
// leftover) on disk.
std::optional<std::string> NextProfileDir(ProfileManager* manager) {
  for (int tries = 0; tries < 100; ++tries) {
    const std::optional<std::string> dir = NextProfileDirCandidate();
    if (!dir) {
      return std::nullopt;
    }
    const base::FilePath path = manager->user_data_dir().AppendASCII(*dir);
    if (!base::PathExists(path) &&
        !base::PathExists(
            base::FilePath(path.value() + FILE_PATH_LITERAL(".koan-moving")))) {
      return dir;
    }
  }
  return std::nullopt;
}

// The host's containers and extensions, read from its files before it
// loads, and a new folder for each container. Nullopt if a folder can't be
// had.
std::optional<Journal> Plan(ProfileManager* manager,
                            const base::FilePath& host_dir) {
  std::string preferences;
  std::string secure_preferences;
  base::ReadFileToStringWithMaxSize(
      host_dir.Append(chrome::kPreferencesFilename), &preferences,
      kMaxPreferencesBytes);
  migration::HostContainers host = migration::ReadHostContainers(preferences);
  Journal journal;
  if (host.migrate.empty()) {
    return journal;
  }
  base::ReadFileToStringWithMaxSize(
      host_dir.Append(chrome::kSecurePreferencesFilename), &secure_preferences,
      kMaxPreferencesBytes);
  const importer::SourceExtensionPrefs extension_prefs =
      importer::ParseExtensionPrefs(preferences, secure_preferences);
  const base::DictValue* ublock =
      extension_prefs.settings.FindDict(kUBlockOriginId);
  const bool ublock_on_in_host = ublock && importer::WasEnabled(*ublock);
  // The host's Chrome Web Store extensions that are on (the import's own
  // reading, as #645 installs them).
  std::vector<std::string> on_in_host;
  for (const importer::ImportedExtension& extension :
       importer::ReadExtensions(host_dir).store) {
    if (extension.enabled) {
      on_in_host.push_back(extension.id);
    }
  }
  for (migration::Container& container : host.migrate) {
    const std::optional<std::string> dir = NextProfileDir(manager);
    if (!dir) {
      LOG(ERROR) << "Koan profile migration: no free profile folder";
      return std::nullopt;
    }
    Entry entry;
    entry.extensions = migration::ExtensionsOnIn(container, on_in_host);
    entry.ublock_on = ublock_on_in_host &&
                      !container.extensions_off.contains(kUBlockOriginId);
    entry.container = std::move(container);
    entry.dir = *dir;
    journal.entries.push_back(std::move(entry));
  }
  return journal;
}

enum class MoveResult { kDone, kStopped, kFailed };

// Step 1's file moves (koan_profile_migration_files.h): each can run again.
MoveResult MoveFiles(const base::FilePath& user_data_dir,
                     const base::FilePath& host_dir,
                     const Journal& journal) {
  for (size_t i = 0; i < journal.entries.size(); ++i) {
    const Entry& entry = journal.entries[i];
    const base::FilePath profile_dir = user_data_dir.AppendASCII(entry.dir);
    const base::FilePath partition =
        migration::PartitionDir(host_dir, entry.container.domain);
    if (g_fail_move == i || !migration::MovePartition(partition, profile_dir)) {
      LOG(ERROR) << "Koan profile migration: couldn't move \""
                 << entry.container.name << "\"'s data";
      return MoveResult::kFailed;
    }
    if (g_stop_after_moves && i + 1 >= *g_stop_after_moves) {
      return MoveResult::kStopped;
    }
    // Its caches, where they are elsewhere (the user cache folder).
    const base::FilePath partition_cache = CacheOf(partition);
    const base::FilePath profile_cache = CacheOf(profile_dir);
    if (partition_cache != partition && profile_cache != profile_dir) {
      migration::MoveCache(partition_cache, profile_cache);
    }
    if (!migration::CopySharedData(host_dir, profile_dir, SharedFiles())) {
      return MoveResult::kFailed;
    }
    importer::CopyExtensionStorage(host_dir, profile_dir, StorageIdsOf(entry));
  }
  return MoveResult::kDone;
}

// Puts every container's folder back where it was, so the containers work
// as before.
// Returns false if a folder couldn't go back: then the journal stays, and the
// next start carries the migration on, so no data is left in a folder
// nothing names.
bool RollBack(const base::FilePath& user_data_dir,
              const base::FilePath& host_dir,
              const Journal& journal) {
  bool back = true;
  for (const Entry& entry : journal.entries) {
    const base::FilePath profile_dir = user_data_dir.AppendASCII(entry.dir);
    const base::FilePath partition =
        migration::PartitionDir(host_dir, entry.container.domain);
    if (base::PathExists(profile_dir)) {
      migration::RemoveCopiedData(profile_dir, SharedFiles(),
                                  StorageIdsOf(entry));
    }
    // A cache is only a cache.
    const base::FilePath profile_cache = CacheOf(profile_dir);
    if (profile_cache != profile_dir) {
      base::DeletePathRecursively(profile_cache);
    }
    if (!migration::MovePartitionBack(profile_dir, partition)) {
      LOG(ERROR) << "Koan profile migration: couldn't put \""
                 << entry.container.name << "\"'s data back from "
                 << profile_dir;
      back = false;
    }
  }
  return back;
}

// Chromium's attributes entry, Koan's list (name, colour) and the
// container's record, for each moved container whose folder is still
// there (not deleted since, in a run whose step 2 hadn't finished).
void Register(ProfileManager* manager,
              const base::FilePath& user_data_dir,
              const Journal& journal) {
  ProfileAttributesStorage& storage = manager->GetProfileAttributesStorage();
  ScopedListPrefUpdate list(LocalState(), prefs::kRealProfiles);
  ScopedDictPrefUpdate migration_pref(LocalState(), prefs::kProfileMigration);
  for (const Entry& entry : journal.entries) {
    const base::FilePath path = user_data_dir.AppendASCII(entry.dir);
    if (!base::DirectoryExists(path) ||
        IsProfileDirectoryMarkedForDeletion(path)) {
      continue;
    }
    const std::u16string name = base::UTF8ToUTF16(entry.container.name);
    if (!storage.GetProfileAttributesWithPath(path)) {
      // As CreateMultiProfileAsync() adds it before the profile is made:
      // the profile's prefs take its name when it first loads.
      ProfileAttributesInitParams params;
      params.profile_path = path;
      params.profile_name = name;
      params.icon_index = ::profiles::GetPlaceholderAvatarIndex();
      storage.AddProfile(std::move(params));
    }
    if (!real_profiles::FindProfile(list.Get(), entry.dir) &&
        AddProfile(list.Get(), entry.dir, name, Palette())) {
      real_profiles::SetProfileColor(list.Get(), entry.dir,
                                     entry.container.color);
      // Its proxy (#795), listed with it in the same write, so that its
      // first network context already goes through it.
      if (entry.container.proxy) {
        SetProfileProxySetting(list.Get(), entry.dir, entry.container.proxy);
      }
    }
    migration::AddMigratedContainer(migration_pref.Get(),
                                    entry.container.container, entry.dir);
  }
}

void RecordFailedAttempt() {
  ScopedDictPrefUpdate update(LocalState(), prefs::kProfileMigration);
  update->Set(migration::kFailedAttemptsKey,
              update->FindInt(migration::kFailedAttemptsKey).value_or(0) + 1);
}

// Done at `version`: kVersion, or for a journal just finished the version of
// the build that planned it (Journal::migration_version).
void MarkDone(int version) {
  {
    ScopedDictPrefUpdate update(LocalState(), prefs::kProfileMigration);
    update->Set(migration::kVersionKey, version);
    update->Remove(migration::kFailedAttemptsKey);
    update->Remove(migration::kHistoryCopiedKey);
  }
  LocalState()->CommitPendingWrite();
}

// The host's own state, from containers to their profiles. Each change is
// one pref of the host's, all written together.
void MapHostPrefs(PrefService* prefs, const ContainerProfiles& migrated) {
  base::ListValue containers = prefs->GetList(prefs::kUserContainers).Clone();
  if (migration::RemoveMigratedContainers(containers, migrated)) {
    prefs->SetList(prefs::kUserContainers, std::move(containers));
  }
  base::ListValue spaces = prefs->GetList(prefs::kWorkspaceList).Clone();
  if (migration::MapStoredSpaces(spaces, migrated)) {
    prefs->SetList(prefs::kWorkspaceList, std::move(spaces));
  }
  base::DictValue sync = prefs->GetDict(prefs::kWindowSyncState).Clone();
  if (migration::MapWindowSyncState(sync, migrated)) {
    prefs->SetDict(prefs::kWindowSyncState, std::move(sync));
  }
  base::ListValue closed = prefs->GetList(prefs::kAutoClosedTabs).Clone();
  if (migration::MapClosedTabs(closed, migrated)) {
    prefs->SetList(prefs::kAutoClosedTabs, std::move(closed));
  }
}

// --- History ---

// Queues the deletion of the host's visits of `container` (#477's deletion
// of a removed profile's history, koan::ResumeForgettingSpaceProfiles():
// from a window, once the session is restored, and again at each start
// until none is left).
void ForgetHostHistory(Profile* host, std::string_view container) {
  ScopedListPrefUpdate update(host->GetPrefs(),
                              prefs::kDeletedContainersHistory);
  const base::Value value(container);
  if (!std::ranges::contains(*update, value)) {
    update->Append(value.Clone());
  }
}

// The host's visits whose copy a run before this one made, when that run
// ended as it should (each history database writes everything as it shuts
// down): queued now, before the windows, so the first one deletes them.
// After a crash the copy is checked first (Finisher::OnVisitsCopied()).
void ForgetCopiedHostHistory(Profile* host) {
  if (ExitTypeService::GetLastSessionExitType(host) == ExitType::kCrashed) {
    return;
  }
  const base::ListValue* copied =
      MigrationPref().FindList(migration::kHistoryCopiedKey);
  if (!copied) {
    return;
  }
  for (const base::Value& container : *copied) {
    if (container.is_string()) {
      ForgetHostHistory(host, container.GetString());
    }
  }
}

struct Visit {
  GURL url;
  std::u16string title;
  base::Time time;
  ui::PageTransition transition = ui::PAGE_TRANSITION_LINK;
  bool hidden = false;
};

// Reads the host's visits tagged with a container's app_id.
class ReadVisitsTask : public history::HistoryDBTask {
 public:
  ReadVisitsTask(std::string app_id,
                 base::OnceCallback<void(std::vector<Visit>)> done)
      : app_id_(std::move(app_id)), done_(std::move(done)) {}

  // history::HistoryDBTask:
  bool RunOnDBThread(history::HistoryBackend* backend,
                     history::HistoryDatabase* db) override {
    history::VisitVector visits;
    db->GetAllVisitsInRange(base::Time(), base::Time::Max(), app_id_,
                            /*max_results=*/0, &visits);
    std::map<history::URLID, history::URLRow> rows;
    for (const history::VisitRow& visit : visits) {
      auto [row, added] = rows.try_emplace(visit.url_id);
      if (added && !db->GetURLRow(visit.url_id, &row->second)) {
        row->second = history::URLRow();
      }
      if (!row->second.url().is_valid()) {
        continue;
      }
      visits_.push_back({.url = row->second.url(),
                         .title = row->second.title(),
                         .time = visit.visit_time,
                         .transition = visit.transition,
                         .hidden = row->second.hidden()});
    }
    return true;
  }
  void DoneRunOnMainThread() override {
    std::move(done_).Run(std::move(visits_));
  }

 private:
  const std::string app_id_;
  base::OnceCallback<void(std::vector<Visit>)> done_;
  std::vector<Visit> visits_;
};

// What AddVisitsTask found.
enum class CopyResult {
  // The host has none: nothing to move.
  kNothing,
  // Added now: in the profile's database, written within seconds.
  kCopiedNow,
  // There already, from an earlier run: on disk.
  kCopiedBefore,
};

// Adds them to the profile's history, tagged as they were: a profile has
// visits with the tag only from here, so a copy is never made twice (the
// backend writes a task's visits in one transaction).
class AddVisitsTask : public history::HistoryDBTask {
 public:
  AddVisitsTask(std::string app_id,
                std::vector<Visit> visits,
                base::OnceCallback<void(CopyResult)> done)
      : app_id_(std::move(app_id)),
        visits_(std::move(visits)),
        done_(std::move(done)) {}

  // history::HistoryDBTask:
  bool RunOnDBThread(history::HistoryBackend* backend,
                     history::HistoryDatabase* db) override {
    history::VisitVector copied;
    db->GetAllVisitsInRange(base::Time(), base::Time::Max(), app_id_,
                            /*max_results=*/1, &copied);
    if (!copied.empty()) {
      result_ = CopyResult::kCopiedBefore;
      return true;
    }
    if (visits_.empty()) {
      result_ = CopyResult::kNothing;
      return true;
    }
    result_ = CopyResult::kCopiedNow;
    for (const Visit& visit : visits_) {
      history::HistoryAddPageArgs args;
      args.url = visit.url;
      args.time = visit.time;
      args.redirects = {visit.url};
      args.transition = visit.transition;
      args.hidden = visit.hidden;
      args.visit_source = history::SOURCE_BROWSED;
      args.consider_for_ntp_most_visited = true;
      args.title = visit.title;
      args.app_id = app_id_;
      backend->AddPage(args);
    }
    return true;
  }
  void DoneRunOnMainThread() override { std::move(done_).Run(result_); }

 private:
  const std::string app_id_;
  const std::vector<Visit> visits_;
  base::OnceCallback<void(CopyResult)> done_;
  // Set on the database's sequence, read after it on the main one.
  CopyResult result_ = CopyResult::kNothing;
};

// --- Koan's uBlock Origin off in a profile ---

// Turns Koan's uBlock Origin off in a profile once it is there: a new
// profile installs its own as it loads (koan_ublock_installer.h).
class UBlockOff : public extensions::ExtensionRegistryObserver {
 public:
  UBlockOff(Profile* profile, base::OnceClosure done)
      : profile_(profile->GetWeakPtr()), done_(std::move(done)) {
    if (TurnOff()) {
      return;
    }
    if (!features::IsBuiltInUBlockOriginEnabled() ||
        base::CommandLine::ForCurrentProcess()->HasSwitch(
            ::switches::kDisableDefaultApps)) {
      // Koan doesn't install it here.
      Done();
      return;
    }
    observation_.Observe(extensions::ExtensionRegistry::Get(profile));
    timeout_.Start(FROM_HERE, kUBlockInstallTimeout,
                   base::BindOnce(&UBlockOff::Done, base::Unretained(this)));
  }
  UBlockOff(const UBlockOff&) = delete;
  UBlockOff& operator=(const UBlockOff&) = delete;
  ~UBlockOff() override = default;

  // extensions::ExtensionRegistryObserver:
  void OnExtensionLoaded(content::BrowserContext* browser_context,
                         const extensions::Extension* extension) override {
    if (extension->id() == kUBlockOriginId) {
      TurnOff();
    }
  }
  void OnShutdown(extensions::ExtensionRegistry* registry) override {
    observation_.Reset();
  }

 private:
  // Whether it is there (now off).
  bool TurnOff() {
    Profile* profile = profile_.get();
    if (!profile ||
        !extensions::ExtensionRegistry::Get(profile)->GetInstalledExtension(
            kUBlockOriginId)) {
      return false;
    }
    extensions::ExtensionRegistrar::Get(profile)->DisableExtension(
        kUBlockOriginId, {extensions::disable_reason::DISABLE_USER_ACTION});
    Done();
    return true;
  }

  void Done() {
    observation_.Reset();
    timeout_.Stop();
    if (done_) {
      std::move(done_).Run();
    }
  }

  const base::WeakPtr<Profile> profile_;
  base::OnceClosure done_;
  base::OneShotTimer timeout_;
  base::ScopedObservation<extensions::ExtensionRegistry,
                          extensions::ExtensionRegistryObserver>
      observation_{this};
};

// --- Step 2 ---

// The background part of step 2 for one run: each container's history and
// extensions, then the migration marked done once everything is on disk.
class Finisher {
 public:
  Finisher(Profile* host,
           const base::FilePath& user_data_dir,
           const Journal& journal)
      : host_(host->GetWeakPtr()),
        user_data_dir_(user_data_dir),
        migration_version_(journal.migration_version) {
    for (const Entry& entry : journal.entries) {
      if (!FindProfile(entry.dir)) {
        // Deleted since its folder moved: nothing left to do for it.
        continue;
      }
      Profile* profile = GetLoadedProfile(entry.dir);
      if (!profile) {
        LOG(ERROR) << "Koan profile migration: " << entry.dir
                   << " didn't load; tried again at the next start";
        again_ = true;
        continue;
      }
      profiles_.push_back(profile->GetWeakPtr());
      entries_.push_back(entry);
    }
  }
  Finisher(const Finisher&) = delete;
  Finisher& operator=(const Finisher&) = delete;
  ~Finisher() = default;

  void Start() {
    // One step per entry for history and extensions, and one for uBO where
    // it is off; one more so nothing ends before every step is started.
    pending_ = 1;
    for (size_t i = 0; i < entries_.size(); ++i) {
      pending_ += 2 + (entries_[i].ublock_on ? 0 : 1);
    }
    for (size_t i = 0; i < entries_.size(); ++i) {
      CopyHistory(i);
      InstallExtensions(i);
      if (!entries_[i].ublock_on) {
        ublock_off_.push_back(std::make_unique<UBlockOff>(
            profiles_[i].get(),
            base::BindOnce(&Finisher::StepDone, weak_factory_.GetWeakPtr())));
      }
    }
    StepDone();
  }

  void AddWaiter(base::OnceClosure done) {
    waiters_.push_back(std::move(done));
  }

 private:
  void CopyHistory(size_t index) {
    Profile* host = host_.get();
    Profile* profile = profiles_[index].get();
    history::HistoryService* from =
        host ? HistoryServiceFactory::GetForProfile(
                   host, ServiceAccessType::EXPLICIT_ACCESS)
             : nullptr;
    history::HistoryService* to =
        profile ? HistoryServiceFactory::GetForProfile(
                      profile, ServiceAccessType::EXPLICIT_ACCESS)
                : nullptr;
    const std::string app_id =
        containers::HistoryAppIdForProfile(entries_[index].container.container);
    if (!from || !to || app_id.empty()) {
      // No history kept (policy), nothing to move.
      StepDone();
      return;
    }
    from->ScheduleDBTask(
        FROM_HERE,
        std::make_unique<ReadVisitsTask>(
            app_id, base::BindOnce(&Finisher::OnVisitsRead,
                                   weak_factory_.GetWeakPtr(), index)),
        &tracker_);
  }

  void OnVisitsRead(size_t index, std::vector<Visit> visits) {
    Profile* profile = profiles_[index].get();
    history::HistoryService* to =
        profile ? HistoryServiceFactory::GetForProfile(
                      profile, ServiceAccessType::EXPLICIT_ACCESS)
                : nullptr;
    if (!to) {
      again_ = true;
      StepDone();
      return;
    }
    to->ScheduleDBTask(FROM_HERE,
                       std::make_unique<AddVisitsTask>(
                           containers::HistoryAppIdForProfile(
                               entries_[index].container.container),
                           std::move(visits),
                           base::BindOnce(&Finisher::OnVisitsCopied,
                                          weak_factory_.GetWeakPtr(), index)),
                       &tracker_);
  }

  // The host's visits go only once the profile's copy is on disk: a history
  // database writes a change some seconds after it, so a copy made in this
  // run is left until the next start, which finds it there (or, if this
  // run was killed first, copies again). Then they go through the deletion
  // of a removed profile's history (#477,
  // koan::ResumeForgettingSpaceProfiles()), from a window once the session is
  // restored, and again at each start until none is left.
  void OnVisitsCopied(size_t index, CopyResult result) {
    if (result == CopyResult::kCopiedNow) {
      // The next start, after this one ends, queues the host's deletion
      // before its windows (FinishContainerMigration()).
      ScopedDictPrefUpdate update(LocalState(), prefs::kProfileMigration);
      base::ListValue* copied =
          update->EnsureList(migration::kHistoryCopiedKey);
      const base::Value container(entries_[index].container.container);
      if (!std::ranges::contains(*copied, container)) {
        copied->Append(container.Clone());
      }
      again_ = true;
      StepDone();
      return;
    }
    if (Profile* host = host_.get()) {
      ForgetHostHistory(host, entries_[index].container.container);
    }
    StepDone();
  }

  // The extensions on in the container, from the Chrome Web Store through
  // #645's install, with their state (pins, Incognito, site access) as the
  // host has it; their storage is in the profile already (step 1).
  void InstallExtensions(size_t index) {
    if (entries_[index].extensions.empty()) {
      StepDone();
      return;
    }
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
        base::BindOnce(&importer::ReadExtensions,
                       user_data_dir_.AppendASCII(chrome::kInitialProfile)),
        base::BindOnce(&Finisher::OnHostExtensionsRead,
                       weak_factory_.GetWeakPtr(), index));
  }

  void OnHostExtensionsRead(size_t index, importer::ImportedExtensions host) {
    Profile* profile = profiles_[index].get();
    if (!profile) {
      again_ = true;
      StepDone();
      return;
    }
    importer::ImportedExtensions extensions;
    for (importer::ImportedExtension& extension : host.store) {
      if (std::ranges::contains(entries_[index].extensions, extension.id)) {
        extensions.store.push_back(std::move(extension));
      }
    }
    // The user installed nothing: a page one opens on install (Dark
    // Reader's help) closes (#799).
    std::map<std::string, std::string> names;
    for (const importer::ImportedExtension& extension : extensions.store) {
      names.emplace(extension.id, extension.name);
    }
    base::OnceClosure installed =
        importer::CloseTabsOpenedOnInstallSoon(profile, std::move(names));
    importer::WriteExtensions(profile, std::move(extensions), kSourceName,
                              base::BindOnce(&Finisher::OnExtensionsInstalled,
                                             weak_factory_.GetWeakPtr(), index)
                                  .Then(std::move(installed)));
  }

  void OnExtensionsInstalled(size_t index,
                             importer::ExtensionImportResult result) {
    // One the store couldn't serve now is tried at the next start
    // (koan_real_profiles.cc, as for an import).
    if (!result.pending.empty() || !result.not_brought.empty() ||
        !result.not_in_store.empty()) {
      LOG(WARNING) << "Koan profile migration: " << entries_[index].dir << ": "
                   << result.pending.size() << " extensions pending, "
                   << result.not_brought.size() + result.not_in_store.size()
                   << " not installed";
    }
    StepDone();
  }

  void StepDone() {
    if (--pending_ > 0) {
      return;
    }
    if (again_) {
      Finish();
      return;
    }
    // Everything this run changed reaches the disk before the migration is
    // marked done and its journal goes: the host's prefs (the containers
    // out of its list, its Spaces), the profiles' (their extensions).
    std::vector<PrefService*> prefs;
    if (Profile* host = host_.get()) {
      prefs.push_back(host->GetPrefs());
    }
    for (const base::WeakPtr<Profile>& profile : profiles_) {
      if (profile) {
        prefs.push_back(profile->GetPrefs());
      }
    }
    if (prefs.size() != profiles_.size() + 1) {
      // Shutting down: the next start finishes.
      return;
    }
    base::RepeatingClosure written = base::BarrierClosure(
        prefs.size(),
        base::BindOnce(&Finisher::OnWritten, weak_factory_.GetWeakPtr()));
    for (PrefService* pref_service : prefs) {
      pref_service->CommitPendingWrite(written);
    }
  }

  void OnWritten() {
    MarkDone(migration_version_);
    base::ThreadPool::PostTaskAndReply(
        FROM_HERE,
        {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
         base::TaskShutdownBehavior::BLOCK_SHUTDOWN},
        base::BindOnce(&migration::DeleteJournal, user_data_dir_),
        base::BindOnce(&Finisher::Finish, weak_factory_.GetWeakPtr()));
  }

  void Finish();

  const base::WeakPtr<Profile> host_;
  const base::FilePath user_data_dir_;
  // Journal::migration_version: what the migration is done at.
  const int migration_version_;
  std::vector<Entry> entries_;
  std::vector<base::WeakPtr<Profile>> profiles_;
  // Not all done: step 2 runs again at the next start.
  bool again_ = false;
  int pending_ = 0;
  std::vector<std::unique_ptr<UBlockOff>> ublock_off_;
  std::vector<base::OnceClosure> waiters_;
  base::CancelableTaskTracker tracker_;
  base::WeakPtrFactory<Finisher> weak_factory_{this};
};

std::unique_ptr<Finisher>& CurrentFinisher() {
  static base::NoDestructor<std::unique_ptr<Finisher>> finisher;
  return *finisher;
}

void Finisher::Finish() {
  std::vector<base::OnceClosure> waiters = std::move(waiters_);
  // Gone with its trackers and observers; `this` is deleted here.
  CurrentFinisher().reset();
  for (base::OnceClosure& waiter : waiters) {
    std::move(waiter).Run();
  }
}

}  // namespace

void MigrateContainersBeforeProfilesLoad() {
  if (!IsEnabled()) {
    return;
  }
  ProfileManager* manager = g_browser_process->profile_manager();
  if (!manager) {
    return;
  }
  const base::FilePath user_data_dir = manager->user_data_dir();
  if (IsContainerMigrationDone()) {
    // A journal left by a run that ended as it was marked done.
    migration::DeleteJournal(user_data_dir);
    return;
  }
  const base::FilePath host_dir =
      user_data_dir.AppendASCII(chrome::kInitialProfile);
  std::optional<Journal> journal = migration::ReadJournal(user_data_dir);
  if (!journal) {
    if (base::PathExists(migration::JournalPath(user_data_dir))) {
      // Never guess where the folders are.
      LOG(ERROR) << "Koan profile migration: unreadable journal; nothing done";
      return;
    }
    if (MigrationPref().FindInt(migration::kFailedAttemptsKey).value_or(0) >=
        migration::kMaxFailedAttempts) {
      return;
    }
    journal = Plan(manager, host_dir);
    if (!journal) {
      return;
    }
    if (journal->entries.empty()) {
      MarkDone(migration::kVersion);
      return;
    }
    // Before anything moves: a crash from here on resumes from it.
    if (!migration::WriteJournal(user_data_dir, *journal)) {
      LOG(ERROR) << "Koan profile migration: couldn't write its journal";
      return;
    }
  }
  if (journal->stage == Stage::kMoving) {
    switch (MoveFiles(user_data_dir, host_dir, *journal)) {
      case MoveResult::kStopped:
        return;
      case MoveResult::kFailed:
        if (RollBack(user_data_dir, host_dir, *journal)) {
          migration::DeleteJournal(user_data_dir);
        }
        RecordFailedAttempt();
        LocalState()->CommitPendingWrite();
        return;
      case MoveResult::kDone:
        journal->stage = Stage::kMoved;
        if (!migration::WriteJournal(user_data_dir, *journal)) {
          // The next start finds every move done and goes on.
          return;
        }
        break;
    }
  }
  Register(manager, user_data_dir, *journal);
  LocalState()->CommitPendingWrite();
}

bool FinishContainerMigration(Profile* host) {
  if (!IsEnabled() || IsContainerMigrationDone() || !host ||
      CurrentFinisher()) {
    return false;
  }
  ProfileManager* manager = g_browser_process->profile_manager();
  const base::FilePath user_data_dir = manager->user_data_dir();
  const std::optional<Journal> journal = migration::ReadJournal(user_data_dir);
  if (!journal || journal->stage != Stage::kMoved) {
    return false;
  }
  MapHostPrefs(host->GetPrefs(),
               migration::MigratedContainers(MigrationPref()));
  ForgetCopiedHostHistory(host);
  CurrentFinisher() = std::make_unique<Finisher>(host, user_data_dir, *journal);
  CurrentFinisher()->Start();
  return true;
}

migration::ContainerProfiles MigratedContainerProfiles() {
  if (!IsEnabled()) {
    return {};
  }
  return migration::MigratedContainers(MigrationPref());
}

bool IsContainerMigrationDone() {
  return MigrationPref().FindInt(migration::kVersionKey).value_or(0) >=
         migration::kVersion;
}

void SetContainerMigrationStopForTesting(std::optional<size_t> moves) {
  g_stop_after_moves = moves;
}

void SetContainerMigrationFailureForTesting(std::optional<size_t> index) {
  g_fail_move = index;
}

void WaitForContainerMigrationForTesting(base::OnceClosure done) {
  if (Finisher* finisher = CurrentFinisher().get()) {
    finisher->AddWaiter(std::move(done));
    return;
  }
  std::move(done).Run();
}

}  // namespace koan::real_profiles
