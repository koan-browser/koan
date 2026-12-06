// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/profiles/koan_real_profiles.h"

#include <memory>

#include <algorithm>
#include <map>
#include <set>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/browsing_data/chrome_browsing_data_remover_constants.h"
#include "chrome/browser/chrome_browser_main_extra_parts.h"
#include "chrome/browser/profiles/delete_profile_helper.h"
#include "chrome/browser/profiles/keep_alive/profile_keep_alive_types.h"
#include "chrome/browser/profiles/keep_alive/scoped_profile_keep_alive.h"
#include "chrome/browser/profiles/nuke_profile_directory_utils.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_init_params.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_avatar_icon_util.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_metrics.h"
#include "chrome/browser/profiles/profiles_state.h"
#include "chrome/common/chrome_constants.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/browsing_data_remover.h"
#include "koan/browser/containers/koan_agent_access.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/importer/koan_extension_import.h"
#include "koan/browser/importer/koan_imported_extensions.h"
#include "koan/browser/importer/koan_install_tabs.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_host_prefs.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_profile_migration.h"
#include "koan/browser/profiles/koan_real_profiles_main_parts.h"

namespace koan::real_profiles {

namespace {

PrefService* LocalState() {
  return g_browser_process->local_state();
}

const base::ListValue& List() {
  return LocalState()->GetList(prefs::kRealProfiles);
}

ProfileAttributesEntry* EntryOf(std::string_view dir) {
  return g_browser_process->profile_manager()
      ->GetProfileAttributesStorage()
      .GetProfileAttributesWithPath(PathOf(dir));
}

// Each listed profile, kept loaded while Koan runs (as Arc keeps its
// profiles): no Koan window is one of its browsers, so nothing else holds
// it. (No keep-alive origin is Koan's: kHeadlessCommand is upstream's for a
// profile that belongs to no window.)
std::map<base::FilePath, std::unique_ptr<ScopedProfileKeepAlive>>&
KeepAlives() {
  static base::NoDestructor<
      std::map<base::FilePath, std::unique_ptr<ScopedProfileKeepAlive>>>
      keep_alives;
  return *keep_alives;
}

void KeepLoaded(Profile* profile) {
  std::unique_ptr<ScopedProfileKeepAlive>& keep_alive =
      KeepAlives()[profile->GetPath()];
  if (!keep_alive) {
    keep_alive = std::make_unique<ScopedProfileKeepAlive>(
        profile, ProfileKeepAliveOrigin::kHeadlessCommand);
  }
}

// A profile Chromium made but Koan doesn't list: deleted, so it never shows
// up (its omitted mark isn't stored) and brings up the launch picker.
void DeleteUnlisted(const base::FilePath& path) {
  g_browser_process->profile_manager()
      ->GetDeleteProfileHelper()
      .MaybeScheduleProfileForDeletion(path, base::DoNothing(),
                                       ProfileMetrics::DELETE_PROFILE_SETTINGS);
}

// `dir`: the new profile's folder, filled in once CreateProfile() found it.
void OnProfileCreated(const std::string* dir, Profile* profile) {
  if (dir->empty() || !FindProfile(*dir)) {
    // Deleted while it was being made: Chromium is deleting it.
    return;
  }
  if (!profile) {
    LOG(ERROR) << "Koan profiles: couldn't make " << *dir;
    // Its Spaces read as Default.
    {
      ScopedListPrefUpdate update(LocalState(), prefs::kRealProfiles);
      RemoveProfile(update.Get(), *dir);
    }
    DeleteUnlisted(PathOf(*dir));
    return;
  }
  KeepLoaded(profile);
}

// CreateProfileAt()'s: the profile in `dir` is made, or couldn't be.
void OnProfileAtCreated(const std::string& dir,
                        base::OnceCallback<void(Profile*)> loaded,
                        Profile* profile) {
  if (!FindProfile(dir)) {
    // Deleted while it was being made: Chromium is deleting it.
    std::move(loaded).Run(nullptr);
    return;
  }
  if (!profile) {
    LOG(ERROR) << "Koan profiles: couldn't make " << dir;
    {
      ScopedListPrefUpdate update(LocalState(), prefs::kRealProfiles);
      RemoveProfile(update.Get(), dir);
    }
    DeleteUnlisted(PathOf(dir));
    std::move(loaded).Run(nullptr);
    return;
  }
  KeepLoaded(profile);
  std::move(loaded).Run(profile);
}

// Takes the listed profiles out of Chromium's lists. Omitted isn't stored
// (ProfileAttributesStorage reads every entry as shown), so this runs at
// each start, before ProfilePicker::GetStartupMode() counts the profiles
// (koan_visible_profiles.h). A listed profile Chromium no longer has (deleted
// while Koan wasn't running) leaves the list.
void OmitListedProfiles() {
  std::vector<std::string> gone;
  for (const KoanProfile& profile : GetProfiles()) {
    if (ProfileAttributesEntry* entry = EntryOf(profile.dir)) {
      entry->SetIsOmitted(true);
    } else {
      gone.push_back(profile.dir);
    }
  }
  if (!gone.empty()) {
    ScopedListPrefUpdate update(LocalState(), prefs::kRealProfiles);
    for (const std::string& dir : gone) {
      RemoveProfile(update.Get(), dir);
    }
  }
}

// Loads every listed profile, synchronously: this runs as the initial
// profile is set up, before the windows are restored, while the UI thread
// may still block (as ProfileManager::AutoloadProfiles() loads background
// mode's profiles at the same point).
void LoadListedProfiles(Profile* initial_profile) {
  ProfileManager* manager = g_browser_process->profile_manager();
  for (const KoanProfile& listed : GetProfiles()) {
    const base::FilePath path = PathOf(listed.dir);
    if (initial_profile && initial_profile->GetPath() == path) {
      continue;
    }
    if (Profile* profile = manager->GetProfile(path)) {
      KeepLoaded(profile);
    } else {
      LOG(ERROR) << "Koan profiles: couldn't load " << listed.dir;
    }
  }
}

// The extensions an install into a Koan profile left for later (the store
// couldn't be reached: the migration's, #757, or an import's), tried again
// at each start, as a window's start does for the host's
// (koan_import_summary.cc): a Koan profile has no window of its own.
void ResumeExtensionInstalls(const std::set<std::string>& skip) {
  for (const KoanProfile& listed : GetProfiles()) {
    if (skip.contains(listed.dir)) {
      continue;
    }
    Profile* profile = GetLoadedProfile(listed.dir);
    if (!profile) {
      continue;
    }
    // The pages they open once installed close (#697, #799).
    std::map<std::string, std::string> names;
    for (const base::Value& entry :
         profile->GetPrefs()->GetList(prefs::kImportPendingExtensions)) {
      if (std::optional<importer::ImportedExtension> extension =
              entry.is_dict()
                  ? importer::PendingExtensionFromDict(entry.GetDict())
                  : std::nullopt) {
        names.emplace(extension->id, extension->name);
      }
    }
    if (!names.empty()) {
      base::OnceClosure installed =
          importer::CloseTabsOpenedOnInstallSoon(profile, std::move(names));
      importer::ResumeExtensionImport(
          profile, base::IgnoreArgs<importer::ExtensionImportResult>(
                       std::move(installed)));
    }
  }
}

// Runs `done` once the removal it observes is done (or the remover goes
// with its profile), then goes. RemoveAndReply() tells only a registered
// observer.
class ClearObserver : public content::BrowsingDataRemover::Observer {
 public:
  ClearObserver(content::BrowsingDataRemover* remover, base::OnceClosure done)
      : remover_(remover), done_(std::move(done)) {
    remover_->AddObserver(this);
  }
  ClearObserver(const ClearObserver&) = delete;
  ClearObserver& operator=(const ClearObserver&) = delete;
  ~ClearObserver() override = default;

  // content::BrowsingDataRemover::Observer:
  void OnBrowsingDataRemoverDone(uint64_t failed_data_types) override {
    remover_->RemoveObserver(this);
    std::move(done_).Run();
    delete this;
  }

 private:
  const raw_ptr<content::BrowsingDataRemover> remover_;
  base::OnceClosure done_;
};

// containers::AgentAccessPrefsOf(): the tabs of one of Koan's profiles take
// the host's "What agents can use" switches, which Settings shows (#760). A
// profile's own are its defaults, every switch on. Null, so every block
// applies, without the host.
const PrefService* AgentAccessPrefs(content::BrowserContext* context) {
  Profile* profile = Profile::FromBrowserContext(context);
  if (IsEnabled() && !DirOf(profile).empty()) {
    Profile* host = g_browser_process->profile_manager()->GetProfileByPath(
        PathOf(chrome::kInitialProfile));
    return host ? host->GetPrefs() : nullptr;
  }
  return profile->GetPrefs();
}

// koan::KoanPrefsOf(): Koan's settings for a tab, renderer or page of one of
// Koan's profiles are the host's (#759), which Settings shows; null for any
// other profile's prefs, which read their own.
PrefService* HostPrefsFor(const PrefService& prefs) {
  ProfileManager* manager =
      g_browser_process ? g_browser_process->profile_manager() : nullptr;
  if (!IsEnabled() || !manager || !LocalState()) {
    return nullptr;
  }
  Profile* host = GetHostProfile();
  if (!host || host->GetPrefs() == &prefs) {
    return nullptr;
  }
  for (const KoanProfile& listed : GetProfiles()) {
    Profile* profile = manager->GetProfileByPath(PathOf(listed.dir));
    if (!profile) {
      continue;
    }
    if (profile->GetPrefs() == &prefs) {
      return host->GetPrefs();
    }
    // (Its off-the-record profiles read the host's too.)
    for (Profile* otr : profile->GetAllOffTheRecordProfiles()) {
      if (otr->GetPrefs() == &prefs) {
        return host->GetPrefs();
      }
    }
  }
  return nullptr;
}

class RealProfilesMainParts : public ChromeBrowserMainExtraParts {
 public:
  RealProfilesMainParts() = default;
  RealProfilesMainParts(const RealProfilesMainParts&) = delete;
  RealProfilesMainParts& operator=(const RealProfilesMainParts&) = delete;
  ~RealProfilesMainParts() override = default;

  // ChromeBrowserMainExtraParts:
  void PreProfileInit() override {
    containers::SetAgentAccessPrefsSource(&AgentAccessPrefs);
    SetHostPrefsSource(&HostPrefsFor);
    if (IsEnabled()) {
      // First, so the containers it makes profiles of are omitted too.
      MigrateContainersBeforeProfilesLoad();
      OmitListedProfiles();
    }
  }
  void PostProfileInit(Profile* profile, bool is_initial_profile) override {
    if (IsEnabled() && is_initial_profile) {
      LoadListedProfiles(profile);
      // The migration installs its profiles' own (#757); two installs of
      // one extension at once would collide.
      std::set<std::string> migrating;
      if (FinishContainerMigration(profile)) {
        for (const auto& [container, dir] : MigratedContainerProfiles()) {
          migrating.insert(dir);
        }
      }
      ResumeExtensionInstalls(migrating);
    }
  }
};

}  // namespace

bool IsEnabled() {
  return features::IsRealProfilesEnabled();
}

base::span<const tab_groups::TabGroupColorId> Palette() {
  return containers::UserContainerColors();
}

std::vector<KoanProfile> GetProfiles() {
  return ParseProfiles(List());
}

std::optional<KoanProfile> FindProfile(std::string_view dir) {
  return real_profiles::FindProfile(List(), dir);
}

std::string SpaceProfileIfListed(std::string_view stored) {
  return stored.empty() ? std::string() : ListedSpaceProfile(List(), stored);
}

base::FilePath PathOf(std::string_view dir) {
  return g_browser_process->profile_manager()->user_data_dir().Append(
      base::FilePath::FromUTF8Unsafe(dir));
}

Profile* GetLoadedProfile(std::string_view dir) {
  return FindProfile(dir)
             ? g_browser_process->profile_manager()->GetProfileByPath(
                   PathOf(dir))
             : nullptr;
}

std::string DirOf(const Profile* profile) {
  if (!profile) {
    return std::string();
  }
  const std::string dir =
      profile->GetOriginalProfile()->GetBaseName().AsUTF8Unsafe();
  return FindProfile(dir) ? dir : std::string();
}

Profile* GetHostProfile() {
  ProfileManager* manager = g_browser_process->profile_manager();
  return manager ? manager->GetProfileByPath(
                       manager->user_data_dir().Append(chrome::kInitialProfile))
                 : nullptr;
}

std::optional<std::string> CreateProfile(std::u16string_view name) {
  if (!IsEnabled() || !IsValidProfileName(name)) {
    return std::nullopt;
  }
  ProfileAttributesStorage& storage =
      g_browser_process->profile_manager()->GetProfileAttributesStorage();
  std::set<base::FilePath> before;
  for (const ProfileAttributesEntry* entry :
       storage.GetAllProfilesAttributes()) {
    before.insert(entry->GetPath());
  }
  const std::u16string trimmed(base::TrimWhitespace(name, base::TRIM_ALL));
  // Its folder and attributes entry are made now (the one entry that wasn't
  // there before); the profile loads in the background.
  auto pending = std::make_unique<std::string>();
  std::string* dir = pending.get();
  ProfileManager::CreateMultiProfileAsync(
      trimmed, ::profiles::GetPlaceholderAvatarIndex(), /*is_hidden=*/false,
      base::BindOnce(&OnProfileCreated, base::Owned(std::move(pending))));
  for (ProfileAttributesEntry* entry : storage.GetAllProfilesAttributes()) {
    if (before.contains(entry->GetPath())) {
      continue;
    }
    const std::string found = entry->GetPath().BaseName().AsUTF8Unsafe();
    // Listed first: only Koan's profiles may be omitted without being
    // ephemeral (the patch to profile_attributes_entry.cc).
    {
      ScopedListPrefUpdate update(LocalState(), prefs::kRealProfiles);
      if (!AddProfile(update.Get(), found, trimmed, Palette())) {
        DeleteUnlisted(entry->GetPath());
        return std::nullopt;
      }
    }
    entry->SetIsOmitted(true);
    *dir = found;
    return found;
  }
  return std::nullopt;
}

std::optional<KoanProfile> FindProfileNamed(std::u16string_view name) {
  const std::string trimmed =
      base::UTF16ToUTF8(base::TrimWhitespace(name, base::TRIM_ALL));
  for (KoanProfile& profile : GetProfiles()) {
    if (profile.name == trimmed) {
      return std::move(profile);
    }
  }
  return std::nullopt;
}

std::optional<std::string> NextProfileDirCandidate() {
  if (!IsEnabled() || !::profiles::IsMultipleProfilesEnabled()) {
    return std::nullopt;
  }
  ProfileManager* manager = g_browser_process->profile_manager();
  ProfileAttributesStorage& storage = manager->GetProfileAttributesStorage();
  for (int tries = 0; tries < 100; ++tries) {
    const base::FilePath path = manager->GenerateNextProfileDirectoryPath();
    const std::string dir = path.BaseName().AsUTF8Unsafe();
    if (path.DirName() == manager->user_data_dir() && IsProfileDir(dir) &&
        !FindProfile(dir) && !storage.GetProfileAttributesWithPath(path) &&
        !IsProfileDirectoryMarkedForDeletion(path)) {
      return dir;
    }
  }
  return std::nullopt;
}

bool CreateProfileAt(std::string_view dir,
                     std::u16string_view name,
                     base::OnceCallback<void(Profile*)> loaded) {
  if (!IsEnabled() || !IsValidProfileName(name) || !IsProfileDir(dir) ||
      FindProfile(dir)) {
    return false;
  }
  ProfileManager* manager = g_browser_process->profile_manager();
  ProfileAttributesStorage& storage = manager->GetProfileAttributesStorage();
  const base::FilePath path = PathOf(dir);
  if (storage.GetProfileAttributesWithPath(path) ||
      manager->GetProfileByPath(path)) {
    return false;
  }
  const std::u16string trimmed(base::TrimWhitespace(name, base::TRIM_ALL));
  // Listed first: only Koan's profiles may be omitted without being
  // ephemeral (the patch to profile_attributes_entry.cc).
  {
    ScopedListPrefUpdate update(LocalState(), prefs::kRealProfiles);
    if (!AddProfile(update.Get(), dir, trimmed, Palette())) {
      return false;
    }
  }
  ProfileAttributesInitParams params;
  params.profile_path = path;
  params.profile_name = trimmed;
  params.icon_index = ::profiles::GetPlaceholderAvatarIndex();
  storage.AddProfile(std::move(params));
  if (ProfileAttributesEntry* entry =
          storage.GetProfileAttributesWithPath(path)) {
    entry->SetIsOmitted(true);
  }
  manager->CreateProfileAsync(
      path,
      base::BindOnce(&OnProfileAtCreated, std::string(dir), std::move(loaded)));
  return true;
}

bool RenameProfile(std::string_view dir, std::u16string_view name) {
  {
    ScopedListPrefUpdate update(LocalState(), prefs::kRealProfiles);
    if (!real_profiles::RenameProfile(update.Get(), dir, name)) {
      return false;
    }
  }
  // Chromium's own name for it too (its folder's shortcuts, chrome://
  // pages that name the profile).
  if (ProfileAttributesEntry* entry = EntryOf(dir)) {
    entry->SetLocalProfileName(
        std::u16string(base::TrimWhitespace(name, base::TRIM_ALL)),
        /*is_default_name=*/false);
  }
  return true;
}

bool SetProfileColor(std::string_view dir, tab_groups::TabGroupColorId color) {
  if (!std::ranges::contains(Palette(), color)) {
    return false;
  }
  ScopedListPrefUpdate update(LocalState(), prefs::kRealProfiles);
  return real_profiles::SetProfileColor(update.Get(), dir, color);
}

bool ClearProfileData(std::string_view dir, base::OnceClosure done) {
  Profile* profile = GetLoadedProfile(dir);
  if (!profile) {
    return false;
  }
  content::BrowsingDataRemover* remover = profile->GetBrowsingDataRemover();
  remover->RemoveAndReply(
      base::Time(), base::Time::Max(),
      chrome_browsing_data_remover::IMPORTANT_SITES_DATA_TYPES,
      chrome_browsing_data_remover::ALL_ORIGIN_TYPES,
      new ClearObserver(remover, std::move(done)));
  return true;
}

bool DeleteProfile(std::string_view dir) {
  if (!FindProfile(dir)) {
    return false;
  }
  {
    ScopedListPrefUpdate update(LocalState(), prefs::kRealProfiles);
    RemoveProfile(update.Get(), dir);
  }
  const base::FilePath path = PathOf(dir);
  // Chromium's deletion holds the profile while it deletes it.
  KeepAlives().erase(path);
  g_browser_process->profile_manager()
      ->GetDeleteProfileHelper()
      .MaybeScheduleProfileForDeletion(path, base::DoNothing(),
                                       ProfileMetrics::DELETE_PROFILE_SETTINGS);
  return true;
}

std::unique_ptr<ChromeBrowserMainExtraParts> CreateMainParts() {
  return std::make_unique<RealProfilesMainParts>();
}

}  // namespace koan::real_profiles
