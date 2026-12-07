// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_chromium_profile_importer.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/barrier_closure.h"
#include "base/callback_list.h"
#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/scoped_refptr.h"
#include "base/scoped_observation.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "build/build_config.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/importer/external_process_importer_host.h"
#include "chrome/browser/importer/in_process_importer_bridge.h"
#include "chrome/browser/importer/profile_writer.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/common/importer/importer_autofill_form_data_entry.h"
#include "chrome/common/importer/importer_bridge.h"
#include "components/bookmarks/browser/base_bookmark_model_observer.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/browser/bookmark_node.h"
#include "components/bookmarks/common/bookmark_pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url_service.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/storage_partition_config.h"
#include "extensions/browser/extension_registry.h"
#include "koan/browser/importer/koan_chromium_profile_reader.h"
#include "koan/browser/importer/koan_chromium_settings_reader.h"
#include "koan/browser/importer/koan_chromium_settings_writer.h"
#include "koan/browser/importer/koan_chromium_site_data.h"
#include "koan/browser/importer/koan_extension_import.h"
#include "koan/browser/importer/koan_import_platform.h"
#include "koan/browser/importer/koan_import_sources.h"
#include "koan/browser/importer/koan_import_targets.h"
#include "koan/browser/importer/koan_imported_extensions.h"
#include "koan/browser/importer/koan_imported_spaces.h"
#include "koan/browser/importer/koan_imported_tabs.h"
#include "koan/browser/importer/koan_site_data_import.h"
#include "koan/browser/importer/koan_site_storage_restart.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_bookmark_spaces_rule.h"
#include "koan/browser/ui/views/koan_import_summary.h"
#include "koan/browser/ui/views/koan_space_history.h"
#include "koan/browser/ui/views/koan_space_import.h"
#include "url/gurl.h"

namespace koan::importer {

namespace {

using user_data_importer::ImportItem;

// Reading another browser's files (and the pre-open steps' copies of them),
// which may wait on the user (a keychain prompt): never blocks shutdown.
constexpr base::TaskTraits kReadTraits = {
    base::MayBlock(), base::TaskPriority::USER_VISIBLE,
    base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN};

// One source profile's data, of the items asked for.
struct SourceProfileData {
  // Its folder and name (Local State's).
  ProfileDir dir;
  // The Koan profile it goes to (KoanProfileOf(), koan_import_targets.h):
  // empty for Koan's Default.
  std::u16string koan_profile;
  std::vector<user_data_importer::ImportedBookmarkEntry> bookmarks;
  std::vector<user_data_importer::ImporterURLRow> history;
  std::vector<user_data_importer::ImportedPasswordForm> passwords;
  // Web Data's (#607).
  std::vector<user_data_importer::SearchEngineInfo> search_engines;
  std::vector<FormEntry> form_entries;
  // Its cookies and site storage (upstream's COOKIES item, #644).
  std::optional<ProfileSiteData> site_data;
  // Its open tabs (kOpenTabsImportItem, #646), with the name and profile of
  // the Space they go in: its own for "All profiles" (never merged with
  // another profile's), else the window's active one.
  std::optional<ImportedSpace> open_tabs;
  // Its extensions (kExtensionsImportItem, #645).
  ImportedExtensions extensions;
  // With real profiles (#758), its settings (kSettingsImportItem, #647),
  // which go into its own Koan profile.
  std::optional<BrowserSettings> settings;
};

struct ImportData {
  // The profiles read: the one asked for, or for "All profiles" each one
  // with data, in Local State's order (the last used first).
  std::vector<SourceProfileData> profiles;
  // Whether each profile's per-profile data goes to its own Koan profile
  // (#656), else all of it to Koan's Default. With real profiles (#758),
  // all of its data.
  bool routed = false;
  // Asked for (kSettingsImportItem, #647): every profile's, merged (shared
  // by every Koan profile). With real profiles, each profile's own instead
  // (SourceProfileData::settings).
  std::optional<BrowserSettings> settings;
  // Asked for (kSpacesImportItem) and found (Arc), or a Space per profile
  // (another browser's "All profiles").
  std::optional<ImportedSpaces> spaces;
};

// The items kept per Koan profile, which make the source's profiles Koan
// profiles (koan_import_targets.h). The item PRs add theirs: cookies and
// site data (#644, upstream's COOKIES), extensions (#645, their "Extensions
// off"), open tabs (#646).
constexpr uint16_t kPerProfileItems =
    kSpacesImportItem | kOpenTabsImportItem | kExtensionsImportItem |
    user_data_importer::HISTORY | user_data_importer::COOKIES;

// The browser's Safe Storage secret: from the keychain (macOS asks the
// user) or the keyring (Linux: the Secret Service, else KWallet, which may
// ask), or with --koan-import-test-root from its Keychain/<item> file.
std::optional<std::string> SafeStorageSecret(const KnownBrowser& browser) {
  if (HasTestRoot()) {
    std::string secret;
    if (!base::ReadFileToString(SearchRoot()
                                    .AppendASCII("Keychain")
                                    .AppendASCII(browser.keychain_service),
                                &secret)) {
      return std::nullopt;
    }
    return std::string(base::TrimWhitespaceASCII(secret, base::TRIM_ALL));
  }
#if BUILDFLAG(IS_MAC)
  return ReadKeychainSecret(browser.keychain_service, browser.keychain_account);
#else
  return ReadKeyringSecret(browser.secret_application, browser.kwallet_folder,
                           browser.keychain_service);
#endif
}

// The keys of `browser`'s saved passwords; none on macOS without its
// keychain secret, only those saved without a keyring on Linux without its
// keyring secret.
std::vector<PasswordKey> PasswordKeysOf(const KnownBrowser& browser) {
  std::optional<std::string> secret = SafeStorageSecret(browser);
#if BUILDFLAG(IS_MAC)
  if (!secret) {
    LOG(WARNING) << "Koan import: no " << browser.keychain_service
                 << " key (denied or missing); passwords, cards and cookies "
                    "not imported";
    return {};
  }
  return MacPasswordKeys(*secret);
#else
  if (!secret) {
    LOG(WARNING) << "Koan import: no " << browser.keychain_service
                 << " in the keyring (denied or missing); only passwords, "
                    "cards and cookies saved without a keyring imported";
  }
  return LinuxPasswordKeys(secret);
#endif
}

// The browser's Safe Storage keys for one import: the keychain or keyring
// is asked once, the first time a profile has something to decrypt, and
// every profile of the run uses that answer (one key per browser; macOS
// asks the user).
class SafeStorageKeys {
 public:
  explicit SafeStorageKeys(const KnownBrowser* browser) : browser_(browser) {}

  base::span<const PasswordKey> Get() {
    if (!keys_) {
      keys_ = browser_ && !browser_->keychain_service.empty()
                  ? PasswordKeysOf(*browser_)
                  : std::vector<PasswordKey>();
    }
    return *keys_;
  }

 private:
  const raw_ptr<const KnownBrowser> browser_;
  std::optional<std::vector<PasswordKey>> keys_;
};

// The bookmarks of one profile of several, in a folder named after it (the
// bookmarks bar's directly, the other roots' in their own folder inside it):
// the writer puts the folders on the bar when it is empty, else in its
// "Imported from" folder.
void AddProfileBookmarks(
    std::vector<user_data_importer::ImportedBookmarkEntry> bookmarks,
    const std::u16string& folder,
    std::vector<user_data_importer::ImportedBookmarkEntry>& out) {
  for (user_data_importer::ImportedBookmarkEntry& entry : bookmarks) {
    if (!folder.empty()) {
      // The bar's own folder name (the path's first) gives way to the
      // profile's; the other roots' stay inside it.
      if (entry.in_toolbar && !entry.path.empty()) {
        entry.path[0] = folder;
      } else {
        entry.path.insert(entry.path.begin(), folder);
      }
      entry.in_toolbar = false;
    }
    out.push_back(std::move(entry));
  }
}

// On the thread pool: what `items` asks for of one source profile (Read<Item>
// of koan_import_targets.h), from copies of its files.
SourceProfileData ReadSourceProfile(const ProfileDir& dir,
                                    std::u16string koan_profile,
                                    uint16_t items,
                                    const KnownBrowser* browser,
                                    SafeStorageKeys& keys) {
  SourceProfileData data{.dir = dir, .koan_profile = std::move(koan_profile)};
  if (items & user_data_importer::FAVORITES) {
    for (const char* file : {"Bookmarks", "AccountBookmarks"}) {
      std::string json;
      if (base::ReadFileToString(dir.path.AppendASCII(file), &json)) {
        std::ranges::move(ParseBookmarksJson(json),
                          std::back_inserter(data.bookmarks));
      }
    }
  }
  if (items & user_data_importer::HISTORY) {
    data.history = ReadHistory(dir.path.AppendASCII("History"));
  }
  const base::FilePath web_data = dir.path.AppendASCII("Web Data");
  if (items & user_data_importer::SEARCH_ENGINES) {
    data.search_engines = ReadSearchEngines(web_data);
  }
  if (items & user_data_importer::AUTOFILL_FORM_DATA) {
    data.form_entries = ReadFormEntries(web_data);
  }
  if (items & kExtensionsImportItem) {
    data.extensions = ReadExtensions(dir.path);
  }
  if (items & user_data_importer::COOKIES) {
    // The key only when there are cookies to decrypt.
    data.site_data =
        ReadSiteData(dir.path, base::PathExists(CookiesFileOf(dir.path))
                                   ? keys.Get()
                                   : base::span<const PasswordKey>());
  }
  if ((items & user_data_importer::PASSWORDS) && browser &&
      !browser->keychain_service.empty()) {
    std::vector<base::FilePath> login_files;
    for (const char* file : {"Login Data", "Login Data For Account"}) {
      if (base::FilePath login_file = dir.path.AppendASCII(file);
          base::PathExists(login_file)) {
        login_files.push_back(std::move(login_file));
      }
    }
    // The keychain or keyring is asked only when there are passwords to
    // decrypt.
    if (!login_files.empty()) {
      const base::span<const PasswordKey> login_keys = keys.Get();
      for (const base::FilePath& file : login_files) {
        if (!login_keys.empty()) {
          std::ranges::move(ReadLogins(file, login_keys),
                            std::back_inserter(data.passwords));
        }
      }
    }
  }
  return data;
}

// On the thread pool: what `items` asks for from `source_path`, one
// profile's folder or, for "All profiles", the "User Data" folder (every
// profile with data, in one run; Arc's #481, every Chromium browser's #631),
// profile by profile (#656).
// `real`: Koan's real profiles are on (#758): the main source profile goes
// to Koan's Default, each other one wholly into its own Koan profile.
ImportData ReadImport(const base::FilePath& source_path,
                      uint16_t items,
                      bool real) {
  ImportData data;
  const KnownBrowser* browser = FindBrowser(SearchRoot(), source_path);
  const bool all_profiles = IsAllProfilesPath(source_path);
  const base::FilePath user_data_dir =
      all_profiles ? source_path : source_path.DirName();
  // The profiles to read, with their names (Local State's).
  std::vector<ProfileDir> profiles;
  for (ProfileDir& profile : ChromiumProfilesWithData(user_data_dir)) {
    if (all_profiles || profile.path == source_path) {
      profiles.push_back(std::move(profile));
    }
  }
  if (!all_profiles && profiles.empty()) {
    profiles.push_back({.path = source_path});
  }
  std::vector<ArcProfile> source_profiles;
  for (const ProfileDir& profile : profiles) {
    source_profiles.push_back(
        {.dir = profile.path.BaseName().AsUTF8Unsafe(), .name = profile.name});
  }
  // Several source profiles ("All profiles") or Arc's, whose Spaces have
  // profiles: each source profile's per-profile items go to its Koan profile
  // (#656), as its Space does (#481, #607), when the import asks for one.
  const bool arc = browser && browser->arc_sidebar;
  data.routed =
      browser && (all_profiles || arc) && (real || (items & kPerProfileItems));
  // With real profiles, Koan's Default can take the main profile's site
  // storage (at a restart, koan_site_storage_restart.h), as Arc's.
  const MainProfile main =
      arc || real ? MainProfile::kToKoanDefault : MainProfile::kOwnProfile;
  SafeStorageKeys keys(browser);
  for (size_t i = 0; i < profiles.size(); ++i) {
    data.profiles.push_back(
        ReadSourceProfile(profiles[i],
                          data.routed ? KoanProfileOf(source_profiles[i], main)
                                      : std::u16string(),
                          items, browser, keys));
  }
  // Settings and site permissions (#647), the Chromium profile's: the
  // single settings of the first profile that has them (the last used
  // first), every profile's site exceptions, zoom levels, addresses and
  // cards.
  if ((items & kSettingsImportItem) && real) {
    // Each profile's into its own Koan profile.
    for (size_t i = 0; i < profiles.size(); ++i) {
      data.profiles[i].settings =
          ReadBrowserSettings(profiles[i].path, [&] { return keys.Get(); });
    }
  } else if (items & kSettingsImportItem) {
    BrowserSettings settings;
    for (const ProfileDir& profile : profiles) {
      MergeBrowserSettings(
          ReadBrowserSettings(profile.path, [&] { return keys.Get(); }),
          settings);
    }
    data.settings = std::move(settings);
  }
  // Arc's sidebar: its Spaces as Koan's, each in its Arc profile's Koan
  // profile, with Arc's link rules as routes; else (without the Spaces
  // item) as bookmarks, each profile's its own.
  std::string sidebar;
  const base::FilePath arc_dir = user_data_dir.DirName();
  if (browser && browser->arc_sidebar &&
      (items & (user_data_importer::FAVORITES | kSpacesImportItem)) &&
      base::ReadFileToString(arc_dir.AppendASCII(kArcSidebarFile), &sidebar)) {
    if (items & kSpacesImportItem) {
      data.spaces = ParseArcSpaces(sidebar, source_profiles);
      std::string link_rules;
      if (base::ReadFileToString(arc_dir.AppendASCII(kArcLinkRoutingFile),
                                 &link_rules)) {
        AddArcLinkRules(link_rules, *data.spaces);
      }
    } else {
      for (SourceProfileData& profile : data.profiles) {
        std::ranges::move(
            ParseArcSidebar(sidebar,
                            profile.dir.path.BaseName().AsUTF8Unsafe()),
            std::back_inserter(profile.bookmarks));
      }
    }
  }
  // Another browser's "All profiles" (Helium's, Chrome's...; #607): a Space
  // per profile, each in its Koan profile.
  // Their open tabs come in those Spaces too.
  if (all_profiles && browser && !browser->arc_sidebar &&
      (items & (kSpacesImportItem | kOpenTabsImportItem))) {
    data.spaces = ChromiumProfileSpaces(source_profiles, main);
  }
  // Open tabs (#646), a source profile at a time: for "All profiles" in its
  // Space (ChromiumProfileSpaces()'s, by folder) and Koan profile; else the
  // one profile's in the window's active Space, under the name the user
  // gave that profile, if any (WriteOpenTabs()).
  if ((items & kOpenTabsImportItem) && browser && !browser->arc_sidebar) {
    for (SourceProfileData& source : data.profiles) {
      std::optional<ImportedSpace> tabs = ReadOpenTabs(source.dir.path);
      if (!tabs || (tabs->items.empty() && tabs->tabs.empty())) {
        continue;
      }
      if (all_profiles) {
        if (!data.spaces) {
          continue;
        }
        const auto space = std::ranges::find(
            data.spaces->spaces, source.dir.path.BaseName().AsUTF8Unsafe(),
            &ImportedSpace::source_id);
        if (space == data.spaces->spaces.end()) {
          continue;
        }
        tabs->name = space->name;
        tabs->profile = source.koan_profile;
      } else {
        // Never the browser's own name for a profile ("Your Helium").
        tabs->name =
            source.dir.default_name ? std::u16string() : source.dir.name;
      }
      source.open_tabs = std::move(tabs);
    }
  }
  return data;
}

// On the thread pool: the pre-open steps of the new Koan profiles, each
// with the source profile that made it (koan_import_targets.h).
void PrepareNewKoanProfiles(
    uint16_t items,
    std::vector<std::pair<base::FilePath, base::FilePath>> new_profiles) {
  for (const auto& [source_profile_dir, storage_dir] : new_profiles) {
    PrepareNewKoanProfile(items, source_profile_dir, storage_dir);
  }
}

// An import under way, from its read to its end, on the UI thread.
struct ImportRun {
  // The bridge writes to `writer`, which this keeps alive, and tells `host`,
  // which deletes itself once the import ends or is cancelled.
  scoped_refptr<ImporterBridge> bridge;
  base::WeakPtr<ExternalProcessImporterHost> host;
  scoped_refptr<ProfileWriter> writer;
  base::WeakPtr<Profile> profile;
  uint16_t items = 0;
  std::u16string browser_name;
  ImportData data;
  // The target of each of `data.profiles` (targets.targets), in order.
  ImportTargets targets;
  // Koan's real profiles are on (#758): each target is a profile of its
  // own (ImportTarget::profile_dir), written through its own ProfileWriter.
  bool real = false;
  // With real profiles: the new profiles' folders filled so far.
  std::set<std::string> filled;
  // With real profiles: each source profile's Koan profile folder by its
  // name (the Spaces' import, koan_space_import.h).
  RealProfileDirs real_profile_dirs;
  // With real profiles: the folder of the Koan profile whose settings page
  // started the import, which takes Koan's Default's place (#816), or empty.
  std::string default_dir;
};

// With real profiles (#758): runs `write` with a bridge to source profile
// `i`'s Koan profile (a ProfileWriter of its own, upstream's per-Profile
// writer; the import's own for Koan's Default), unless that profile went
// away.
template <typename Write>
void WithTargetBridge(ImportRun& run, size_t i, Write write) {
  Profile* host = run.profile.get();
  Profile* target =
      host ? TargetProfileOf(host, run.targets.targets[i]) : nullptr;
  if (!target) {
    return;
  }
  if (target == host) {
    write(*run.bridge);
    return;
  }
  // (The bridge holds the writer weakly.)
  auto writer = base::MakeRefCounted<ProfileWriter>(target);
  auto bridge =
      base::MakeRefCounted<InProcessImporterBridge>(writer.get(), run.host);
  write(*bridge);
}

// With real profiles: the distinct Koan profiles the import writes into
// that are still there, the host (Koan's Default) included if it is one.
std::vector<Profile*> TargetProfiles(const ImportRun& run) {
  std::vector<Profile*> profiles;
  Profile* host = run.profile.get();
  if (!host) {
    return profiles;
  }
  for (const ImportTarget& target : run.targets.targets) {
    Profile* profile = TargetProfileOf(host, target);
    if (profile && !std::ranges::contains(profiles, profile)) {
      profiles.push_back(profile);
    }
  }
  return profiles;
}

// An open tabs write (#646): one source profile's tabs, and the Koan
// profile (Serialize()d user container, its import target) of their Space.
struct OpenTabsWrite {
  raw_ref<const ImportedSpace> tabs;
  // With real profiles, its real profile's folder instead.
  std::string container;
};

// On the UI thread: makes the Spaces of `plan` (if any) in `profile`, then
// each source profile's open tabs (#646) in its Space, as a step of the
// import `bridge` reports. Chromium's import dialog counts an import that
// ended no item as failed, so Spaces or tabs asked for without the
// bookmarks are reported as the bookmarks' item (Arc calls its Essentials
// Favorites).
void WriteSpaces(const scoped_refptr<ImporterBridge>& bridge,
                 const base::WeakPtr<ExternalProcessImporterHost>& host,
                 const base::WeakPtr<Profile>& profile,
                 uint16_t items,
                 const ImportedSpaces* plan,
                 base::span<const OpenTabsWrite> open_tabs = {},
                 const RealProfileDirs* real_profiles = nullptr) {
  const bool as_item = !(items & user_data_importer::FAVORITES);
  if (as_item) {
    bridge->NotifyItemStarted(user_data_importer::FAVORITES);
  }
  if (profile && plan) {
    const size_t count = ImportSpaces(profile.get(), *plan, real_profiles);
    VLOG(1) << "Koan import: " << count << " Spaces";
  }
  for (const OpenTabsWrite& write : open_tabs) {
    if (profile) {
      WriteOpenTabs(profile.get(), *write.tabs, write.container, real_profiles);
    }
  }
  if (as_item && host) {
    bridge->NotifyItemEnded(user_data_importer::FAVORITES);
  }
}

// The bookmarks bar Chromium's importer writes to: the account's, if the
// user has one.
const bookmarks::BookmarkNode* BookmarkBarOf(bookmarks::BookmarkModel* model) {
  if (const bookmarks::BookmarkNode* bar = model->account_bookmark_bar_node()) {
    return bar;
  }
  return model->bookmark_bar_node();
}

// On the UI thread: writes the settings into `profile`, as a step of the
// import `bridge` reports; asked for without any of upstream's items, as
// the search engines' item (the import dialog counts an import that ended no
// item as failed).
void WriteSettings(const scoped_refptr<ImporterBridge>& bridge,
                   const base::WeakPtr<ExternalProcessImporterHost>& host,
                   const base::WeakPtr<Profile>& profile,
                   uint16_t items,
                   const BrowserSettings& settings) {
  const bool as_item = !(items & user_data_importer::ALL);
  if (as_item) {
    bridge->NotifyItemStarted(user_data_importer::SEARCH_ENGINES);
  }
  if (profile) {
    WriteBrowserSettings(profile.get(), settings);
  }
  if (as_item && host) {
    bridge->NotifyItemEnded(user_data_importer::SEARCH_ENGINES);
  }
}

// One source profile's bookmarks as its own, in the Spaces `space_ids` of
// its Koan profile (bookmarks per Space, #480; #656): the bookmarks bar's on
// the bar, the other roots' in a folder `folder_name` on it, as Chromium's
// importer puts them on an empty bar; each node added to the bar belongs to
// those Spaces, so the bar of another Koan profile's Space doesn't show it.
// Returns whether the bar's own bookmarks were added.
bool AddBookmarksInSpaces(
    bookmarks::BookmarkModel* model,
    const std::vector<user_data_importer::ImportedBookmarkEntry>& entries,
    const std::vector<std::string>& space_ids,
    const std::u16string& folder_name) {
  const bookmarks::BookmarkNode* bar = BookmarkBarOf(model);
  // The nodes this profile adds to the bar, which its folders are found in.
  std::vector<const bookmarks::BookmarkNode*> added;
  const bookmarks::BookmarkNode* other_folder = nullptr;
  bool toolbar_added = false;
  const auto add_child_folder = [&](const bookmarks::BookmarkNode* parent,
                                    const std::u16string& title) {
    const bookmarks::BookmarkNode* folder =
        model->AddFolder(parent, parent->children().size(), title);
    if (parent == bar) {
      added.push_back(folder);
    }
    return folder;
  };
  model->BeginExtensiveChanges();
  // The bar's first, as Chromium's importer orders them.
  for (const bool toolbar : {true, false}) {
    for (const user_data_importer::ImportedBookmarkEntry& entry : entries) {
      if (entry.in_toolbar != toolbar ||
          (!entry.is_folder && !entry.url.is_valid())) {
        continue;
      }
      const bookmarks::BookmarkNode* parent = bar;
      if (!toolbar) {
        if (!other_folder) {
          other_folder = add_child_folder(bar, folder_name);
        }
        parent = other_folder;
      }
      // The bar's own name (the path's first) is the bar itself.
      for (size_t i = toolbar ? 1 : 0; i < entry.path.size(); ++i) {
        const std::u16string& title = entry.path[i];
        const auto is_folder = [&](const auto& node) {
          return node->is_folder() && node->GetTitle() == title;
        };
        const bookmarks::BookmarkNode* found = nullptr;
        if (parent == bar) {
          // Only a folder of this profile's on the bar.
          const auto it = std::ranges::find_if(added, is_folder);
          found = it == added.end() ? nullptr : *it;
        } else if (const auto it =
                       std::ranges::find_if(parent->children(), is_folder);
                   it != parent->children().end()) {
          found = it->get();
        }
        parent = found ? found : add_child_folder(parent, title);
      }
      const bookmarks::BookmarkNode* node =
          entry.is_folder
              ? model->AddFolder(parent, parent->children().size(), entry.title)
              : model->AddURL(parent, parent->children().size(), entry.title,
                              entry.url, nullptr, entry.creation_time);
      if (parent == bar) {
        added.push_back(node);
        toolbar_added = true;
      }
    }
  }
  const std::string spaces = bookmark_spaces::Serialize(space_ids);
  for (const bookmarks::BookmarkNode* node : added) {
    model->SetNodeMetaInfo(node, bookmark_spaces::kMetaInfoKey, spaces);
  }
  model->EndExtensiveChanges();
  return toolbar_added;
}

// The bookmarks of every source profile read: each profile's as its own in
// its Koan profile's Spaces when the import routes them and every profile
// with bookmarks has Spaces with ids (bookmarks per Space on); else in one
// go, as Chromium's importers do, several profiles' in a folder each.
void WriteBookmarks(ImportRun& run) {
  const std::u16string folder_name = u"Imported from " + run.browser_name;
  Profile* profile = run.profile.get();
  bookmarks::BookmarkModel* model =
      profile ? BookmarkModelFactory::GetForBrowserContext(profile) : nullptr;
  if (run.data.routed && model && model->loaded() &&
      profile->GetPrefs()->GetBoolean(prefs::kBookmarksPerSpace)) {
    const std::map<std::string, std::vector<std::string>> spaces =
        SpaceIdsByProfile(profile);
    bool in_spaces = true;
    for (size_t i = 0; i < run.data.profiles.size(); ++i) {
      if (!run.data.profiles[i].bookmarks.empty() &&
          !spaces.contains(run.targets.targets[i].container)) {
        in_spaces = false;
      }
    }
    if (in_spaces) {
      const bool bar_was_empty = BookmarkBarOf(model)->children().empty();
      bool toolbar_added = false;
      for (size_t i = 0; i < run.data.profiles.size(); ++i) {
        if (!run.data.profiles[i].bookmarks.empty()) {
          toolbar_added |= AddBookmarksInSpaces(
              model, run.data.profiles[i].bookmarks,
              spaces.at(run.targets.targets[i].container), folder_name);
        }
      }
      // As Chromium's importer: the user used a bar, so it shows.
      if (bar_was_empty && toolbar_added) {
        profile->GetPrefs()->SetBoolean(bookmarks::prefs::kShowBookmarkBar,
                                        true);
      }
      return;
    }
  }
  std::vector<user_data_importer::ImportedBookmarkEntry> bookmarks;
  const bool several = run.data.profiles.size() > 1;
  for (SourceProfileData& source : run.data.profiles) {
    const std::u16string folder =
        !several ? std::u16string()
        : source.dir.name.empty()
            ? source.dir.path.BaseName().LossyDisplayName()
            : source.dir.name;
    AddProfileBookmarks(std::move(source.bookmarks), folder, bookmarks);
  }
  if (!bookmarks.empty()) {
    run.bridge->AddBookmarks(bookmarks, folder_name);
  }
}

// The extensions step (#645), after everything else: each source profile's
// extensions in turn into the Chromium profile, which every Koan profile
// shares (one a source profile before brought is already there, so each
// comes once, the first profile's state winning), then turned off in each
// Koan profile whose source profiles didn't have them
// (TurnOffMissingExtensions()); then the summary and the import's end. With
// real profiles (#758), each source profile's into its own Koan profile,
// nothing turned off.
struct ExtensionsWrite {
  std::unique_ptr<ImportRun> run;
  // The next source profile to write.
  size_t next = 0;
  // Asked for without an item the import dialog sees end: reported as the
  // bookmarks' item, as WriteSpaces() does.
  bool as_item = false;
  // Each source profile's store extensions (ids), in order.
  std::vector<std::set<std::string>> source_ids;
  // Closes the pages they open on install (#697).
  std::unique_ptr<ExtensionTabCloser> tab_closer;
  ExtensionImportResult result;
};

void WriteNextExtensions(std::unique_ptr<ExtensionsWrite> write,
                         ExtensionImportResult written) {
  ExtensionImportResult& result = write->result;
  // A name once (an extension in several source profiles).
  const auto add = [](std::vector<std::string>& from,
                      std::vector<std::string>& into) {
    for (std::string& name : from) {
      if (!std::ranges::contains(into, name)) {
        into.push_back(std::move(name));
      }
    }
  };
  add(written.pending, result.pending);
  add(written.not_in_store, result.not_in_store);
  add(written.not_brought, result.not_brought);
  // An extension in several source profiles is brought for each: counted
  // once (#696).
  add(written.brought_ids, result.brought_ids);
  add(written.welcome_closed, result.welcome_closed);
  add(written.installed_ids, result.installed_ids);
  ImportRun& run = *write->run;
  Profile* profile = run.profile.get();
  while (profile && write->next < run.data.profiles.size()) {
    const size_t i = write->next++;
    // With real profiles, into the source profile's own Koan profile.
    Profile* target =
        run.real ? TargetProfileOf(profile, run.targets.targets[i]) : profile;
    if (!target) {
      continue;
    }
    ImportedExtensions next = std::move(run.data.profiles[i].extensions);
    const std::string browser_name = base::UTF16ToUTF8(run.browser_name);
    WriteExtensions(target, std::move(next), browser_name,
                    base::BindOnce(&WriteNextExtensions, std::move(write)));
    return;
  }
  if (profile && run.real) {
    // Each Koan profile has its own extensions: none to turn off.
    ShowExtensionImportSummary(profile, std::move(result),
                               std::move(write->tab_closer));
  } else if (profile) {
    // Only those this import installed: one the user had stays as it was
    // in every Koan profile.
    std::vector<std::set<std::string>> installed;
    for (const std::set<std::string>& ids : write->source_ids) {
      std::set<std::string>& brought = installed.emplace_back();
      for (const std::string& id : ids) {
        if (std::ranges::contains(result.installed_ids, id)) {
          brought.insert(id);
        }
      }
    }
    TurnOffMissingExtensions(profile, run.targets, installed);
    // Shown again if a page opened a moment after its install is closed.
    ShowExtensionImportSummary(profile, std::move(result),
                               std::move(write->tab_closer));
  }
  if (run.host) {
    if (write->as_item) {
      run.bridge->NotifyItemEnded(user_data_importer::FAVORITES);
    }
    run.bridge->NotifyEnded();
  }
}

void WriteExtensionsThenEnd(std::unique_ptr<ImportRun> run) {
  if (!run->host) {
    return;
  }
  if (!run->profile || !(run->items & kExtensionsImportItem)) {
    run->bridge->NotifyEnded();
    return;
  }
  auto write = std::make_unique<ExtensionsWrite>();
  write->as_item =
      !(run->items & (user_data_importer::ALL | kSettingsImportItem |
                      kSpacesImportItem | kOpenTabsImportItem));
  if (write->as_item) {
    run->bridge->NotifyItemStarted(user_data_importer::FAVORITES);
  }
  // uBlock Origin is shared too: one restore, the first source profile's
  // (Local State's order: the last used first). With real profiles, one per
  // Koan profile, each has its own.
  std::set<Profile*> ublock;
  // The pages of those the import installs (not those Koan has) are closed.
  std::map<std::string, std::string> installing;
  Profile* host = run->profile.get();
  for (size_t i = 0; i < run->data.profiles.size(); ++i) {
    SourceProfileData& source = run->data.profiles[i];
    Profile* target =
        run->real ? TargetProfileOf(host, run->targets.targets[i]) : host;
    std::set<std::string>& ids = write->source_ids.emplace_back();
    if (!target) {
      continue;
    }
    const extensions::ExtensionRegistry* registry =
        extensions::ExtensionRegistry::Get(target);
    for (const ImportedExtension& extension : source.extensions.store) {
      ids.insert(extension.id);
      if (!registry->GetInstalledExtension(extension.id)) {
        installing.emplace(extension.id, extension.name);
      }
    }
    if (ublock.contains(target)) {
      source.extensions.ublock.reset();
    }
    if (source.extensions.ublock) {
      ublock.insert(target);
    }
  }
  write->tab_closer =
      run->real ? CloseTabsOpenedOnInstall(TargetProfiles(*run),
                                           std::move(installing))
                : CloseTabsOpenedOnInstall(host, std::move(installing));
  write->run = std::move(run);
  WriteNextExtensions(std::move(write), ExtensionImportResult());
}

// On the UI thread, the import's end: the cookies (#644), each source
// profile's into its Koan profile's partition (its site storage was copied
// by the pre-open step, koan_import_targets.h), then the end. Written by Koan
// through the partitions' cookie managers, which ProfileWriter can't.
void WriteCookiesThenEnd(std::unique_ptr<ImportRun> run) {
  Profile* profile = run->profile.get();
  if (!run->host || !profile || !(run->items & user_data_importer::COOKIES)) {
    WriteExtensionsThenEnd(std::move(run));
    return;
  }
  run->bridge->NotifyItemStarted(user_data_importer::COOKIES);
  std::vector<
      std::pair<content::StoragePartition*, std::vector<net::CanonicalCookie>>>
      writes;
  for (size_t i = 0; i < run->data.profiles.size(); ++i) {
    if (std::optional<ProfileSiteData>& data = run->data.profiles[i].site_data;
        data && !data->cookies.empty()) {
      if (run->real) {
        // Into the default partition of the source profile's own.
        if (Profile* target =
                TargetProfileOf(profile, run->targets.targets[i])) {
          writes.emplace_back(target->GetDefaultStoragePartition(),
                              std::move(data->cookies));
        }
        continue;
      }
      writes.emplace_back(profile->GetStoragePartition(PartitionConfigOf(
                              profile, run->targets.targets[i])),
                          std::move(data->cookies));
    }
  }
  base::RepeatingClosure barrier = base::BarrierClosure(
      writes.size(),
      base::BindOnce(
          [](std::unique_ptr<ImportRun> run) {
            if (run->host) {
              run->bridge->NotifyItemEnded(user_data_importer::COOKIES);
            }
            WriteExtensionsThenEnd(std::move(run));
          },
          std::move(run)));
  for (auto& [partition, cookies] : writes) {
    WriteCookies(partition, std::move(cookies), barrier);
  }
}

// With real profiles (#758), on the UI thread once the Spaces are made:
// each source profile's items into its own Koan profile, through that
// profile's ProfileWriter (WithTargetBridge()), item by item as WriteItems()
// reports them. No visit tags and no bookmarks per Space: a Koan profile's
// history and bookmarks are its own.
void WriteRealProfileItems(std::unique_ptr<ImportRun> run) {
  ImportRun& r = *run;
  const auto write = [&](ImportItem item, auto add) {
    if (!r.host || !(r.items & item)) {
      return;
    }
    r.bridge->NotifyItemStarted(item);
    add();
    if (r.host) {
      r.bridge->NotifyItemEnded(item);
    }
  };
  const size_t count = r.data.profiles.size();
  // History first, as Chromium's importers do.
  write(user_data_importer::HISTORY, [&] {
    for (size_t i = 0; i < count; ++i) {
      const std::vector<user_data_importer::ImporterURLRow>& history =
          r.data.profiles[i].history;
      if (!history.empty()) {
        WithTargetBridge(r, i, [&](ImporterBridge& bridge) {
          bridge.SetHistoryItems(
              history, user_data_importer::VISIT_SOURCE_SAFARI_IMPORTED);
        });
      }
    }
  });
  // As Chromium's importer writes one profile's: the bar's on an empty bar,
  // else in "Imported from <browser>".
  write(user_data_importer::FAVORITES, [&] {
    const std::u16string folder_name = u"Imported from " + r.browser_name;
    for (size_t i = 0; i < count; ++i) {
      const std::vector<user_data_importer::ImportedBookmarkEntry>& bookmarks =
          r.data.profiles[i].bookmarks;
      if (!bookmarks.empty()) {
        WithTargetBridge(r, i, [&](ImporterBridge& bridge) {
          bridge.AddBookmarks(bookmarks, folder_name);
        });
      }
    }
  });
  write(user_data_importer::PASSWORDS, [&] {
    for (size_t i = 0; i < count; ++i) {
      WithTargetBridge(r, i, [&](ImporterBridge& bridge) {
        for (const user_data_importer::ImportedPasswordForm& form :
             r.data.profiles[i].passwords) {
          bridge.SetPasswordForm(form);
        }
      });
    }
  });
  write(user_data_importer::SEARCH_ENGINES, [&] {
    for (size_t i = 0; i < count; ++i) {
      const std::vector<user_data_importer::SearchEngineInfo>& engines =
          r.data.profiles[i].search_engines;
      if (!engines.empty()) {
        WithTargetBridge(r, i, [&](ImporterBridge& bridge) {
          // Not one with the host and path of one Koan has (its own Google).
          bridge.SetKeywords(engines, /*unique_on_host_and_path=*/true);
        });
      }
    }
  });
  write(user_data_importer::AUTOFILL_FORM_DATA, [&] {
    for (size_t i = 0; i < count; ++i) {
      std::vector<ImporterAutofillFormDataEntry> entries;
      for (FormEntry& entry : r.data.profiles[i].form_entries) {
        ImporterAutofillFormDataEntry& out = entries.emplace_back();
        out.name = std::move(entry.name);
        out.value = std::move(entry.value);
        out.times_used = entry.times_used;
        out.first_used = entry.first_used;
        out.last_used = entry.last_used;
      }
      if (!entries.empty()) {
        WithTargetBridge(r, i, [&](ImporterBridge& bridge) {
          bridge.SetAutofillFormData(entries);
        });
      }
    }
  });
  // After the search engines, so that an imported one can be the default;
  // each source profile's into its own Koan profile.
  if (r.host && (r.items & kSettingsImportItem)) {
    const bool as_item = !(r.items & user_data_importer::ALL);
    if (as_item) {
      r.bridge->NotifyItemStarted(user_data_importer::SEARCH_ENGINES);
    }
    for (size_t i = 0; i < count; ++i) {
      Profile* host = r.profile.get();
      Profile* target =
          host ? TargetProfileOf(host, r.targets.targets[i]) : nullptr;
      if (target && r.data.profiles[i].settings) {
        WriteBrowserSettings(target, *r.data.profiles[i].settings);
      }
    }
    if (as_item && r.host) {
      r.bridge->NotifyItemEnded(user_data_importer::SEARCH_ENGINES);
    }
  }
  WriteCookiesThenEnd(std::move(run));
}

// On the UI thread, once the Spaces are made: hands each source profile's
// data to its Koan profile, item by item, as Chromium's utility process
// importers report theirs (one import, every profile in each item's step).
void WriteItems(std::unique_ptr<ImportRun> run) {
  if (run->real) {
    WriteRealProfileItems(std::move(run));
    return;
  }
  ImportRun& r = *run;
  const auto write = [&](ImportItem item, auto add) {
    if (!r.host || !(r.items & item)) {
      return;
    }
    r.bridge->NotifyItemStarted(item);
    add();
    if (r.host) {
      r.bridge->NotifyItemEnded(item);
    }
  };
  // History first, as Chromium's importers do (the bookmarks' favicons
  // are kept only for URLs in the history or the bookmarks).
  write(user_data_importer::HISTORY, [&] {
    // Koan's Default's last: another Koan profile's visits are tagged once
    // added (TagImportedVisits()), and must not take its.
    for (const bool to_default : {false, true}) {
      for (size_t i = 0; i < r.data.profiles.size(); ++i) {
        const std::vector<user_data_importer::ImporterURLRow>& history =
            r.data.profiles[i].history;
        const std::string& container = r.targets.targets[i].container;
        if (history.empty() || container.empty() != to_default) {
          continue;
        }
        // History treats every imported source alike (visit_database.cc);
        // there is none for a Chromium browser.
        r.bridge->SetHistoryItems(
            history, user_data_importer::VISIT_SOURCE_SAFARI_IMPORTED);
        if (!container.empty() && r.profile) {
          std::vector<std::pair<GURL, base::Time>> visits;
          for (const user_data_importer::ImporterURLRow& row : history) {
            visits.emplace_back(row.url, row.last_visit);
          }
          TagImportedVisits(r.profile.get(), container, std::move(visits));
        }
      }
    }
  });
  write(user_data_importer::FAVORITES, [&] { WriteBookmarks(r); });
  // Every Koan profile's: passwords, search engines and form entries are
  // the Chromium profile's, which they share.
  write(user_data_importer::PASSWORDS, [&] {
    for (const SourceProfileData& source : r.data.profiles) {
      for (const user_data_importer::ImportedPasswordForm& form :
           source.passwords) {
        r.bridge->SetPasswordForm(form);
      }
    }
  });
  write(user_data_importer::SEARCH_ENGINES, [&] {
    // A keyword once: the main profile's, else the first's.
    std::vector<user_data_importer::SearchEngineInfo> engines;
    for (SourceProfileData& source : r.data.profiles) {
      for (user_data_importer::SearchEngineInfo& engine :
           source.search_engines) {
        if (std::ranges::none_of(
                engines,
                [&](const user_data_importer::SearchEngineInfo& other) {
                  return other.keyword == engine.keyword;
                })) {
          engines.push_back(std::move(engine));
        }
      }
    }
    if (!engines.empty()) {
      // Not one with the host and path of one Koan has (its own Google).
      r.bridge->SetKeywords(engines, /*unique_on_host_and_path=*/true);
    }
  });
  write(user_data_importer::AUTOFILL_FORM_DATA, [&] {
    std::vector<ImporterAutofillFormDataEntry> entries;
    for (SourceProfileData& source : r.data.profiles) {
      for (FormEntry& entry : source.form_entries) {
        ImporterAutofillFormDataEntry& out = entries.emplace_back();
        out.name = std::move(entry.name);
        out.value = std::move(entry.value);
        out.times_used = entry.times_used;
        out.first_used = entry.first_used;
        out.last_used = entry.last_used;
      }
    }
    if (!entries.empty()) {
      r.bridge->SetAutofillFormData(entries);
    }
  });
  // After the search engines, so that an imported one can be the default.
  if (r.host && (r.items & kSettingsImportItem) && r.data.settings) {
    WriteSettings(r.bridge, r.host, r.profile, r.items, *r.data.settings);
  }
  WriteCookiesThenEnd(std::move(run));
}

// On the UI thread, after the pre-open steps: the new Koan profiles join the
// user's list; then the Spaces, so that the bookmarks can belong to them
// (making a Space opens its Koan profile's storage); then the items, once
// the Spaces have updated (a posted task), when window sync has given the
// new Spaces their ids.
void WriteImport(std::unique_ptr<ImportRun> run) {
  if (!run->host) {
    return;
  }
  Profile* host = run->profile.get();
  if (host && !run->real) {
    ListNewKoanProfiles(host, run->targets);
  }
  if (host && run->real) {
    std::vector<std::pair<base::FilePath, base::FilePath>> open_targets;
    for (size_t i = 0; i < run->data.profiles.size(); ++i) {
      const ImportTarget& target = run->targets.targets[i];
      run->real_profile_dirs.emplace(target.koan_profile, target.profile_dir);
      // A Koan profile that was open already (Default, or one the user had)
      // takes its site storage at a restart (#661); a new one was filled
      // before it first loaded. Like a new one's, it is the first source
      // profile's of those that go to it (a folder takes one staging).
      if (target.profile_dir.empty() ||
          !run->filled.contains(target.profile_dir)) {
        Profile* profile = TargetProfileOf(host, target);
        if (profile && std::ranges::none_of(open_targets, [&](const auto& t) {
              return t.second == profile->GetPath();
            })) {
          open_targets.emplace_back(run->data.profiles[i].dir.path,
                                    profile->GetPath());
        }
      }
    }
    if (run->items & user_data_importer::COOKIES) {
      SetSiteStorageTargetsForRestart(host, std::move(open_targets));
    }
  }
  // Spaces asked for, or the Spaces open tabs go in ("All profiles").
  const ImportedSpaces* plan =
      (run->items & (kSpacesImportItem | kOpenTabsImportItem)) &&
              run->data.spaces
          ? &*run->data.spaces
          : nullptr;
  std::vector<OpenTabsWrite> open_tabs;
  for (size_t i = 0; i < run->data.profiles.size(); ++i) {
    if (const std::optional<ImportedSpace>& tabs =
            run->data.profiles[i].open_tabs) {
      const ImportTarget& target = run->targets.targets[i];
      open_tabs.push_back(
          {.tabs = raw_ref(*tabs),
           .container = run->real ? target.profile_dir : target.container});
    }
  }
  if (plan || !open_tabs.empty()) {
    WriteSpaces(run->bridge, run->host, run->profile, run->items, plan,
                open_tabs, run->real ? &run->real_profile_dirs : nullptr);
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&WriteItems, std::move(run)));
}

// Runs `done` once `profile`'s bookmarks and search engines are loaded,
// which ProfileWriter needs (ExternalProcessImporterHost waits for the
// host's only; a new real profile loads them as it starts), or once the
// profile goes. Deletes itself.
class ProfileModelsWaiter : public bookmarks::BaseBookmarkModelObserver,
                            public ProfileObserver {
 public:
  static void Start(Profile* profile, base::OnceClosure done) {
    (new ProfileModelsWaiter(profile, std::move(done)))->Check();
  }

  ProfileModelsWaiter(const ProfileModelsWaiter&) = delete;
  ProfileModelsWaiter& operator=(const ProfileModelsWaiter&) = delete;

 private:
  ProfileModelsWaiter(Profile* profile, base::OnceClosure done)
      : done_(std::move(done)),
        bookmarks_(BookmarkModelFactory::GetForBrowserContext(profile)),
        search_engines_(TemplateURLServiceFactory::GetForProfile(profile)) {
    // A profile that goes first (deleted meanwhile) ends the wait.
    profile_observation_.Observe(profile);
    if (bookmarks_ && !bookmarks_->loaded()) {
      observation_.Observe(bookmarks_);
    }
    if (search_engines_) {
      search_engines_->Load();
      if (!search_engines_->loaded()) {
        subscription_ =
            search_engines_->RegisterOnLoadedCallback(base::BindOnce(
                &ProfileModelsWaiter::Check, base::Unretained(this)));
      }
    }
  }
  ~ProfileModelsWaiter() override = default;

  void Check() {
    if ((bookmarks_ && !bookmarks_->loaded()) ||
        (search_engines_ && !search_engines_->loaded())) {
      return;
    }
    Finish();
  }

  void Finish() {
    base::OnceClosure done = std::move(done_);
    delete this;
    std::move(done).Run();
  }

  // bookmarks::BaseBookmarkModelObserver:
  void BookmarkModelChanged() override {}
  void BookmarkModelLoaded(bool ids_reassigned) override { Check(); }
  void BookmarkModelBeingDeleted() override { Finish(); }

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override { Finish(); }

  base::OnceClosure done_;
  const raw_ptr<bookmarks::BookmarkModel> bookmarks_;
  const raw_ptr<TemplateURLService> search_engines_;
  base::ScopedObservation<bookmarks::BookmarkModel,
                          bookmarks::BaseBookmarkModelObserver>
      observation_{this};
  base::CallbackListSubscription subscription_;
  base::ScopedObservation<Profile, ProfileObserver> profile_observation_{this};
};

// With real profiles: once every Koan profile written into has loaded its
// bookmarks and search engines, the writes.
void WaitForTargetModels(std::unique_ptr<ImportRun> run) {
  if (!run->host) {
    return;
  }
  const std::vector<Profile*> profiles = TargetProfiles(*run);
  base::RepeatingClosure ready = base::BarrierClosure(
      profiles.size(), base::BindOnce(&WriteImport, std::move(run)));
  for (Profile* profile : profiles) {
    ProfileModelsWaiter::Start(profile, ready);
  }
}

// With real profiles: the source profiles of `run` that went to the new
// profile `dir` go to Koan's Default instead (it couldn't be made).
void ToDefaultInstead(ImportRun& run, const std::string& dir) {
  for (ImportTarget& target : run.targets.targets) {
    if (target.profile_dir == dir) {
      target.profile_dir.clear();
      target.is_new = false;
      if (Profile* host = run.profile.get()) {
        target.storage_dir = host->GetPath();
      }
    }
  }
  run.filled.erase(dir);
}

// With real profiles, once their folders are filled: the new Koan profiles
// are made (real_profiles::CreateProfileAt()) and loaded; one that couldn't
// be takes Koan's Default's place.
void MakeNewRealProfiles(std::unique_ptr<ImportRun> run) {
  std::vector<std::pair<std::string, std::u16string>> to_make;
  for (const ImportTarget& target : run->targets.targets) {
    if (target.is_new) {
      to_make.emplace_back(target.profile_dir, target.koan_profile);
    }
  }
  // Owned by the barrier until every profile is made or given up.
  ImportRun* r = run.get();
  base::RepeatingClosure made = base::BarrierClosure(
      to_make.size(), base::BindOnce(&WaitForTargetModels, std::move(run)));
  for (const auto& [dir, name] : to_make) {
    auto [loaded, refused] = base::SplitOnceCallback(base::BindOnce(
        [](ImportRun* run, const std::string& dir,
           const base::RepeatingClosure& made, Profile* profile) {
          if (!profile) {
            LOG(WARNING) << "Koan import: couldn't make " << dir
                         << "; its data goes to Default";
            ToDefaultInstead(*run, dir);
          }
          made.Run();
        },
        base::Unretained(r), dir, made));
    if (!real_profiles::CreateProfileAt(dir, name, std::move(loaded))) {
      std::move(refused).Run(nullptr);
    }
  }
}

// A new real profile's folder to fill before it is made.
struct NewRealProfile {
  std::string dir;
  base::FilePath source_profile_dir;
  base::FilePath profile_dir;
};

// On the thread pool: fills each new real profile's folder
// (PrepareNewRealProfile()); returns those whose folder was there already
// (a leftover), left alone.
std::vector<std::string> FillRealProfiles(uint16_t items,
                                          std::vector<NewRealProfile> fills) {
  std::vector<std::string> taken;
  for (const NewRealProfile& fill : fills) {
    if (!PrepareNewRealProfile(items, fill.source_profile_dir,
                               fill.profile_dir)) {
      taken.push_back(fill.dir);
    }
  }
  return taken;
}

void FillNewRealProfiles(std::unique_ptr<ImportRun> run, int tries);

// With real profiles: a new profile whose folder was taken gets another, a
// few times, then goes to Koan's Default.
void OnRealProfilesFilled(std::unique_ptr<ImportRun> run,
                          int tries,
                          std::vector<std::string> taken) {
  if (!run->host) {
    return;
  }
  constexpr int kMaxTries = 3;
  for (const std::string& dir : taken) {
    run->filled.erase(dir);
    const std::optional<std::string> next =
        tries < kMaxTries ? real_profiles::NextProfileDirCandidate()
                          : std::nullopt;
    if (!next) {
      ToDefaultInstead(*run, dir);
      continue;
    }
    for (ImportTarget& target : run->targets.targets) {
      if (target.profile_dir == dir) {
        target.profile_dir = *next;
        target.storage_dir = real_profiles::PathOf(*next);
      }
    }
  }
  FillNewRealProfiles(std::move(run), tries + 1);
}

// With real profiles (#758), on the UI thread: the new Koan profiles'
// folders are filled on the thread pool before they are made (the site
// storage, PrepareNewKoanProfile()), then they are made.
void FillNewRealProfiles(std::unique_ptr<ImportRun> run, int tries) {
  std::vector<NewRealProfile> fills;
  for (size_t i = 0; i < run->targets.targets.size(); ++i) {
    const ImportTarget& target = run->targets.targets[i];
    if (target.is_new && run->filled.insert(target.profile_dir).second) {
      fills.push_back({.dir = target.profile_dir,
                       .source_profile_dir = run->data.profiles[i].dir.path,
                       .profile_dir = target.storage_dir});
    }
  }
  if (fills.empty()) {
    MakeNewRealProfiles(std::move(run));
    return;
  }
  const uint16_t items = run->items;
  // As the containers' pre-open steps: one started is finished.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&FillRealProfiles, items, std::move(fills)),
      base::BindOnce(&OnRealProfilesFilled, std::move(run), tries));
}

// On the UI thread, once read: each source profile's Koan profile
// (PlanImportTargets()); the new ones' pre-open steps on the thread pool;
// then the writes.
void OnImportRead(std::unique_ptr<ImportRun> run, ImportData data) {
  if (!run->host) {
    return;
  }
  run->data = std::move(data);
  if (run->real) {
    std::vector<std::u16string> koan_profiles;
    for (const SourceProfileData& source : run->data.profiles) {
      koan_profiles.push_back(source.koan_profile);
    }
    run->targets = PlanRealProfileTargets(koan_profiles, run->default_dir);
    FillNewRealProfiles(std::move(run), /*tries=*/0);
    return;
  }
  std::vector<std::pair<base::FilePath, base::FilePath>> new_profiles;
  if (Profile* profile = run->profile.get()) {
    std::vector<std::u16string> koan_profiles;
    for (const SourceProfileData& source : run->data.profiles) {
      koan_profiles.push_back(source.koan_profile);
    }
    run->targets = PlanImportTargets(profile, koan_profiles);
    for (size_t i = 0; i < run->data.profiles.size(); ++i) {
      if (run->targets.targets[i].is_new) {
        new_profiles.emplace_back(run->data.profiles[i].dir.path,
                                  run->targets.targets[i].storage_dir);
      }
    }
  } else {
    run->targets.targets.resize(run->data.profiles.size());
  }
  if (new_profiles.empty()) {
    WriteImport(std::move(run));
    return;
  }
  const uint16_t items = run->items;
  // The copies may be large (Cache Storage); one started is finished before
  // shutdown, so no Koan profile is left half copied.
  base::ThreadPool::PostTaskAndReply(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&PrepareNewKoanProfiles, items, std::move(new_profiles)),
      base::BindOnce(&WriteImport, std::move(run)));
}

// Zen's Spaces alone: the whole import, reported as WriteSpaces() does.
void EndZenSpacesImport(scoped_refptr<ImporterBridge> bridge,
                        base::WeakPtr<ExternalProcessImporterHost> host,
                        base::WeakPtr<Profile> profile,
                        ImportedSpaces plan) {
  if (!host) {
    return;
  }
  WriteSpaces(bridge, host, profile, kSpacesImportItem, &plan);
  if (host) {
    bridge->NotifyEnded();
  }
}

// Zen's Spaces next to Chromium's import of the rest, which ends by itself.
void MakeZenSpaces(base::WeakPtr<Profile> profile, ImportedSpaces plan) {
  if (profile) {
    const size_t count = ImportSpaces(profile.get(), plan);
    VLOG(1) << "Koan import: " << count << " Spaces from Zen";
  }
}

}  // namespace

bool MaybeStartKoanImport(const user_data_importer::SourceProfile& source,
                          uint16_t& items,
                          Profile* profile,
                          ProfileWriter* writer,
                          base::WeakPtr<ExternalProcessImporterHost> host) {
  // Started from the settings page of one of Koan's real profiles (#816):
  // that profile takes Koan's Default's place among the targets (#758's
  // per-profile path), and Koan's own state (Spaces, open tabs, the saved
  // source) is the host's, as for every other import. (Upstream's own
  // importers write through `writer`, the page's profile's.)
  Profile* const page_profile = profile;
  std::string default_dir;
  if (real_profiles::IsEnabled()) {
    default_dir = real_profiles::DirOf(profile);
    Profile* const host_profile = real_profiles::GetHostProfile();
    if (!default_dir.empty() && host_profile) {
      profile = host_profile;
    } else {
      default_dir.clear();
    }
  }
  // Every import from a browser, from the welcome or Settings, remembers it
  // (#648, #655).
  if (!BundleIdOf(source).empty()) {
    profile->GetPrefs()->SetDict(prefs::kImportSource,
                                 SavedImportSource(source));
  }
  if (IsChromiumProfileSource(source)) {
    if (items & kSettingsImportItem) {
      PrepareSettingsImport(page_profile);
    }
    const bool real = real_profiles::IsEnabled();
    auto run = std::make_unique<ImportRun>();
    run->real = real;
    run->default_dir = std::move(default_dir);
    run->bridge = base::MakeRefCounted<InProcessImporterBridge>(writer, host);
    run->host = std::move(host);
    run->writer = base::WrapRefCounted(writer);
    run->profile = profile->GetWeakPtr();
    run->items = items;
    run->browser_name = source.importer_name;
    run->bridge->NotifyStarted();
    // A thread of its own: upstream's session reader (the open tabs,
    // koan_imported_tabs.h) needs a SingleThreadTaskRunner.
    base::ThreadPool::CreateSingleThreadTaskRunner(
        kReadTraits, base::SingleThreadTaskRunnerThreadMode::DEDICATED)
        ->PostTaskAndReplyWithResult(
            FROM_HERE,
            base::BindOnce(&ReadImport, source.source_path, items, real),
            base::BindOnce(&OnImportRead, std::move(run)));
    return true;
  }
  // Koan's extensions item is a Chromium-format source's only.
  items = static_cast<uint16_t>(items & ~kExtensionsImportItem);
  // Zen's Spaces (a Firefox-format source): never for the utility process.
  if (!(items & kSpacesImportItem)) {
    return false;
  }
  items = static_cast<uint16_t>(items & ~kSpacesImportItem);
  if (!(source.services_supported & kSpacesImportItem)) {
    return false;
  }
  if (items) {
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, kReadTraits,
        base::BindOnce(&ReadZenSpaces, source.source_path),
        base::BindOnce(&MakeZenSpaces, profile->GetWeakPtr()));
    return false;
  }
  scoped_refptr<ImporterBridge> bridge =
      base::MakeRefCounted<InProcessImporterBridge>(writer, host);
  bridge->NotifyStarted();
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, kReadTraits,
      base::BindOnce(&ReadZenSpaces, source.source_path),
      base::BindOnce(&EndZenSpacesImport, std::move(bridge), std::move(host),
                     profile->GetWeakPtr()));
  return true;
}

}  // namespace koan::importer
