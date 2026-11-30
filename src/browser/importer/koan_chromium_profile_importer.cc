// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_chromium_profile_importer.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/scoped_refptr.h"
#include "base/strings/string_util.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "build/build_config.h"
#include "chrome/browser/importer/external_process_importer_host.h"
#include "chrome/browser/importer/in_process_importer_bridge.h"
#include "chrome/browser/importer/profile_writer.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/importer/importer_autofill_form_data_entry.h"
#include "chrome/common/importer/importer_bridge.h"
#include "koan/browser/importer/koan_chromium_profile_reader.h"
#include "koan/browser/importer/koan_chromium_settings_reader.h"
#include "koan/browser/importer/koan_chromium_settings_writer.h"
#include "koan/browser/importer/koan_chromium_site_data.h"
#include "koan/browser/importer/koan_import_platform.h"
#include "koan/browser/importer/koan_import_sources.h"
#include "koan/browser/importer/koan_imported_spaces.h"
#include "koan/browser/importer/koan_imported_tabs.h"
#include "koan/browser/importer/koan_site_data_import.h"
#include "koan/browser/ui/views/koan_space_import.h"

namespace koan::importer {

namespace {

using user_data_importer::ImportItem;

// Arc's main profile, whose Spaces are Koan's own profile's.
constexpr char kArcMainProfileDir[] = "Default";

struct ProfileData {
  std::vector<user_data_importer::ImportedBookmarkEntry> bookmarks;
  std::vector<user_data_importer::ImporterURLRow> history;
  std::vector<user_data_importer::ImportedPasswordForm> passwords;
  // Web Data's (#607).
  std::vector<user_data_importer::SearchEngineInfo> search_engines;
  std::vector<FormEntry> form_entries;
  // Asked for (kSettingsImportItem, #647).
  std::optional<BrowserSettings> settings;
  // Cookies and site storage, a source profile each (#644).
  std::vector<SiteDataImport> site_data;
  // Asked for (kSpacesImportItem) and found (Arc), or a Space per profile
  // (another browser's "All profiles", for its Spaces or its open tabs).
  std::optional<ImportedSpaces> spaces;
  // Each source profile's open tabs (kOpenTabsImportItem, #646), with its
  // Space's name and profile: one entry per profile, never merged (#656).
  std::vector<ImportedSpace> open_tabs;
};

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
    LOG(WARNING)
        << "Koan import: no " << browser.keychain_service
        << " key (denied or missing); passwords, cards and cookies not "
           "imported";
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

// The open tabs of each of `profiles` (#646), read one source profile at a
// time (#656): for "All profiles" each in its Space (`spaces`, from
// ChromiumProfileSpaces(), by folder) and that Space's profile; else the one
// profile's for the window's active Space (no profile, the name the user
// gave the source profile if any: WriteOpenTabs()).
std::vector<ImportedSpace> ReadOpenTabsOf(
    const std::vector<ProfileDir>& profiles,
    bool all_profiles,
    const std::optional<ImportedSpaces>& spaces) {
  std::vector<ImportedSpace> open_tabs;
  const auto read = [&](const base::FilePath& dir, std::u16string name,
                        std::optional<std::u16string> profile) {
    std::optional<ImportedSpace> space = ReadOpenTabs(dir);
    if (space && !(space->items.empty() && space->tabs.empty())) {
      space->name = std::move(name);
      space->profile = std::move(profile);
      open_tabs.push_back(std::move(*space));
    }
  };
  if (!all_profiles) {
    if (!profiles.empty()) {
      // Never the browser's own name for a profile ("Your Helium").
      read(profiles[0].path,
           profiles[0].default_name ? std::u16string() : profiles[0].name,
           std::nullopt);
    }
    return open_tabs;
  }
  if (!spaces) {
    return open_tabs;
  }
  for (const ImportedSpace& space : spaces->spaces) {
    const auto profile =
        std::ranges::find_if(profiles, [&](const ProfileDir& dir) {
          return dir.path.BaseName().AsUTF8Unsafe() == space.source_id;
        });
    if (profile != profiles.end()) {
      read(profile->path, space.name, space.profile);
    }
  }
  return open_tabs;
}

// On the thread pool: what `items` asks for from `source_path`, one
// profile's folder or, for "All profiles", the "User Data" folder (every
// profile with data, in one run; Arc's #481, every Chromium browser's #631).
ProfileData ReadProfile(const base::FilePath& source_path, uint16_t items) {
  ProfileData data;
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
  // The browser's Safe Storage keys, asked for once per import, when there
  // is something to decrypt (passwords, cards, cookies).
  std::optional<std::vector<PasswordKey>> safe_storage_keys;
  const auto keys = [&]() -> base::span<const PasswordKey> {
    if (!safe_storage_keys) {
      safe_storage_keys = browser && !browser->keychain_service.empty()
                              ? PasswordKeysOf(*browser)
                              : std::vector<PasswordKey>();
    }
    return *safe_storage_keys;
  };
  // Several profiles' bookmarks go in a folder each.
  const auto folder_of = [&](const ProfileDir& profile) {
    return profiles.size() < 2    ? std::u16string()
           : profile.name.empty() ? profile.path.BaseName().LossyDisplayName()
                                  : profile.name;
  };
  if (items & user_data_importer::FAVORITES) {
    for (const ProfileDir& profile : profiles) {
      for (const char* file : {"Bookmarks", "AccountBookmarks"}) {
        std::string json;
        if (base::ReadFileToString(profile.path.AppendASCII(file), &json)) {
          AddProfileBookmarks(ParseBookmarksJson(json), folder_of(profile),
                              data.bookmarks);
        }
      }
    }
  }
  // Arc's sidebar: its Spaces as Koan's, each in its Arc profile's Koan
  // profile, with Arc's link rules as routes; else (without the Spaces
  // item) as bookmarks.
  std::string sidebar;
  const base::FilePath arc_dir = user_data_dir.DirName();
  if (browser && browser->arc_sidebar &&
      (items & (user_data_importer::FAVORITES | kSpacesImportItem)) &&
      base::ReadFileToString(arc_dir.AppendASCII(kArcSidebarFile), &sidebar)) {
    if (items & kSpacesImportItem) {
      std::vector<ArcProfile> arc_profiles;
      for (const ProfileDir& profile : profiles) {
        arc_profiles.push_back({.dir = profile.path.BaseName().AsUTF8Unsafe(),
                                .name = profile.name});
      }
      data.spaces = ParseArcSpaces(sidebar, arc_profiles);
      std::string link_rules;
      if (base::ReadFileToString(arc_dir.AppendASCII(kArcLinkRoutingFile),
                                 &link_rules)) {
        AddArcLinkRules(link_rules, *data.spaces);
      }
    } else {
      for (const ProfileDir& profile : profiles) {
        AddProfileBookmarks(
            ParseArcSidebar(sidebar, profile.path.BaseName().AsUTF8Unsafe()),
            folder_of(profile), data.bookmarks);
      }
    }
  }
  // Another browser's "All profiles" (Helium's, Chrome's...; #607): a Space
  // per profile, each in its Koan profile.
  // Their open tabs come in those Spaces too.
  if (all_profiles && browser && !browser->arc_sidebar &&
      (items & (kSpacesImportItem | kOpenTabsImportItem))) {
    std::vector<ArcProfile> source_profiles;
    for (const ProfileDir& profile : profiles) {
      source_profiles.push_back({.dir = profile.path.BaseName().AsUTF8Unsafe(),
                                 .name = profile.name});
    }
    data.spaces = ChromiumProfileSpaces(source_profiles);
  }
  if ((items & kOpenTabsImportItem) && browser && !browser->arc_sidebar) {
    data.open_tabs = ReadOpenTabsOf(profiles, all_profiles, data.spaces);
  }
  if (items & user_data_importer::HISTORY) {
    for (const ProfileDir& profile : profiles) {
      std::ranges::move(ReadHistory(profile.path.AppendASCII("History")),
                        std::back_inserter(data.history));
    }
  }
  // Each profile's own search engines (a keyword once: the first
  // profile's) and form entries, all in Koan's, which its profiles share.
  for (const ProfileDir& profile : profiles) {
    const base::FilePath web_data = profile.path.AppendASCII("Web Data");
    if (items & user_data_importer::SEARCH_ENGINES) {
      for (user_data_importer::SearchEngineInfo& engine :
           ReadSearchEngines(web_data)) {
        if (std::ranges::none_of(
                data.search_engines,
                [&](const user_data_importer::SearchEngineInfo& other) {
                  return other.keyword == engine.keyword;
                })) {
          data.search_engines.push_back(std::move(engine));
        }
      }
    }
    if (items & user_data_importer::AUTOFILL_FORM_DATA) {
      std::ranges::move(ReadFormEntries(web_data),
                        std::back_inserter(data.form_entries));
    }
  }
  std::vector<base::FilePath> login_files;
  for (const ProfileDir& profile : profiles) {
    for (const char* file : {"Login Data", "Login Data For Account"}) {
      login_files.push_back(profile.path.AppendASCII(file));
    }
  }
  // The keychain or keyring is asked only when there are passwords to
  // decrypt, once for every profile (one key per browser).
  if ((items & user_data_importer::PASSWORDS) && browser &&
      !browser->keychain_service.empty() &&
      std::ranges::any_of(login_files, [](const base::FilePath& file) {
        return base::PathExists(file);
      })) {
    if (const base::span<const PasswordKey> login_keys = keys();
        !login_keys.empty()) {
      for (const base::FilePath& file : login_files) {
        std::ranges::move(ReadLogins(file, login_keys),
                          std::back_inserter(data.passwords));
      }
    }
  }
  // Settings and site permissions (#647): the single settings of the first
  // profile that has them (the last used first), every profile's site
  // exceptions, zoom levels, addresses and cards.
  if (items & kSettingsImportItem) {
    BrowserSettings settings;
    for (const ProfileDir& profile : profiles) {
      MergeBrowserSettings(ReadBrowserSettings(profile.path, keys), settings);
    }
    data.settings = std::move(settings);
  }
  // Cookies and site storage (#644), a profile at a time: each into the
  // Koan profile its Space goes in ("All profiles", and Arc's profiles but
  // its main one), else into Koan's own.
  if (items & user_data_importer::COOKIES) {
    const bool arc = browser && browser->arc_sidebar;
    const bool has_cookies =
        std::ranges::any_of(profiles, [](const ProfileDir& profile) {
          return base::PathExists(CookiesFileOf(profile.path));
        });
    const base::span<const PasswordKey> cookie_keys =
        has_cookies ? keys() : base::span<const PasswordKey>();
    for (const ProfileDir& profile : profiles) {
      const std::string dir = profile.path.BaseName().AsUTF8Unsafe();
      SiteDataImport& import = data.site_data.emplace_back();
      if ((all_profiles || arc) && !(arc && dir == kArcMainProfileDir)) {
        import.koan_profile = KoanProfileName(dir, profile.name);
      }
      import.data = ReadSiteData(profile.path, cookie_keys);
    }
  }
  return data;
}

// On the UI thread: makes the Spaces of `plan` (if any) in `profile`, then
// each source profile's open tabs (`open_tabs`, #646) in its Space, as a step
// of the import `bridge` reports. Chromium's import dialog counts an import
// that ended no item as failed, so Spaces or tabs asked for without the
// bookmarks are reported as the bookmarks' item (Arc calls its Essentials
// Favorites).
void WriteSpaces(const scoped_refptr<ImporterBridge>& bridge,
                 const base::WeakPtr<ExternalProcessImporterHost>& host,
                 const base::WeakPtr<Profile>& profile,
                 uint16_t items,
                 const ImportedSpaces* plan,
                 base::span<const ImportedSpace> open_tabs = {}) {
  const bool as_item = !(items & user_data_importer::FAVORITES);
  if (as_item) {
    bridge->NotifyItemStarted(user_data_importer::FAVORITES);
  }
  if (profile && plan) {
    const size_t count = ImportSpaces(profile.get(), *plan);
    VLOG(1) << "Koan import: " << count << " Spaces";
  }
  for (const ImportedSpace& space : open_tabs) {
    if (profile) {
      WriteOpenTabs(profile.get(), space);
    }
  }
  if (as_item && host) {
    bridge->NotifyItemEnded(user_data_importer::FAVORITES);
  }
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

// On the UI thread, the import's end: the Spaces of `spaces` and the open
// tabs (#646) last, as Zen's import makes them, after the cookies and site
// data (whose new Koan profiles are listed by then, so the Spaces and their
// tabs find them by name); then the end.
void EndProfileImport(scoped_refptr<ImporterBridge> bridge,
                      base::WeakPtr<ExternalProcessImporterHost> host,
                      base::WeakPtr<Profile> profile,
                      uint16_t items,
                      std::optional<ImportedSpaces> spaces,
                      std::vector<ImportedSpace> open_tabs) {
  const ImportedSpaces* plan =
      (items & (kSpacesImportItem | kOpenTabsImportItem)) && spaces ? &*spaces
                                                                    : nullptr;
  if (host && (plan || !open_tabs.empty())) {
    WriteSpaces(bridge, host, profile, items, plan, open_tabs);
  }
  if (host) {
    bridge->NotifyEnded();
  }
}

// On the UI thread: hands `data` to the writer through `bridge`, item by
// item, as Chromium's utility process importers report theirs; the cookies
// and site data (written by Koan, which ProfileWriter can't), then the
// Spaces last.
void WriteProfile(scoped_refptr<ImporterBridge> bridge,
                  base::WeakPtr<ExternalProcessImporterHost> host,
                  scoped_refptr<ProfileWriter> writer,
                  base::WeakPtr<Profile> profile,
                  uint16_t items,
                  std::u16string browser_name,
                  ProfileData data) {
  // (The bridge writes to `writer`, which this keeps alive, and tells
  // `host`, which deletes itself once the import ends or is cancelled.)
  const auto write = [&](ImportItem item, auto add) {
    if (!host || !(items & item)) {
      return;
    }
    bridge->NotifyItemStarted(item);
    add();
    if (host) {
      bridge->NotifyItemEnded(item);
    }
  };
  // History first, as Chromium's importers do (the bookmarks' favicons
  // are kept only for URLs in the history or the bookmarks).
  write(user_data_importer::HISTORY, [&] {
    if (!data.history.empty()) {
      // History treats every imported source alike (visit_database.cc);
      // there is none for a Chromium browser.
      bridge->SetHistoryItems(data.history,
                              user_data_importer::VISIT_SOURCE_SAFARI_IMPORTED);
    }
  });
  write(user_data_importer::FAVORITES, [&] {
    if (!data.bookmarks.empty()) {
      bridge->AddBookmarks(data.bookmarks, u"Imported from " + browser_name);
    }
  });
  write(user_data_importer::PASSWORDS, [&] {
    for (const user_data_importer::ImportedPasswordForm& form :
         data.passwords) {
      bridge->SetPasswordForm(form);
    }
  });
  write(user_data_importer::SEARCH_ENGINES, [&] {
    if (!data.search_engines.empty()) {
      // Not one with the host and path of one Koan has (its own Google).
      bridge->SetKeywords(data.search_engines,
                          /*unique_on_host_and_path=*/true);
    }
  });
  write(user_data_importer::AUTOFILL_FORM_DATA, [&] {
    if (data.form_entries.empty()) {
      return;
    }
    std::vector<ImporterAutofillFormDataEntry> entries;
    for (FormEntry& entry : data.form_entries) {
      ImporterAutofillFormDataEntry& out = entries.emplace_back();
      out.name = std::move(entry.name);
      out.value = std::move(entry.value);
      out.times_used = entry.times_used;
      out.first_used = entry.first_used;
      out.last_used = entry.last_used;
    }
    bridge->SetAutofillFormData(entries);
  });
  // After the search engines, so that an imported one can be the default.
  if (host && (items & kSettingsImportItem) && data.settings) {
    WriteSettings(bridge, host, profile, items, *data.settings);
  }
  // Then the cookies and site data, then the Spaces and open tabs
  // (EndProfileImport()).
  base::OnceClosure end =
      base::BindOnce(&EndProfileImport, bridge, host, profile, items,
                     std::move(data.spaces), std::move(data.open_tabs));
  if (!host || !profile || !(items & user_data_importer::COOKIES)) {
    std::move(end).Run();
    return;
  }
  bridge->NotifyItemStarted(user_data_importer::COOKIES);
  ImportSiteData(profile.get(), std::move(data.site_data),
                 base::BindOnce(
                     [](scoped_refptr<ImporterBridge> bridge,
                        base::WeakPtr<ExternalProcessImporterHost> host,
                        base::OnceClosure end) {
                       if (host) {
                         bridge->NotifyItemEnded(user_data_importer::COOKIES);
                       }
                       std::move(end).Run();
                     },
                     bridge, host, std::move(end)));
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

// Reading another browser's files, which may wait on the user (a keychain
// prompt): never blocks shutdown.
constexpr base::TaskTraits kReadTraits = {
    base::MayBlock(), base::TaskPriority::USER_VISIBLE,
    base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN};

}  // namespace

bool MaybeStartKoanImport(const user_data_importer::SourceProfile& source,
                          uint16_t& items,
                          Profile* profile,
                          ProfileWriter* writer,
                          base::WeakPtr<ExternalProcessImporterHost> host) {
  if (IsChromiumProfileSource(source)) {
    if (items & kSettingsImportItem) {
      PrepareSettingsImport(profile);
    }
    scoped_refptr<ImporterBridge> bridge =
        base::MakeRefCounted<InProcessImporterBridge>(writer, host);
    bridge->NotifyStarted();
    // A thread of its own: upstream's session reader (the open tabs,
    // koan_imported_tabs.h) needs a SingleThreadTaskRunner.
    base::ThreadPool::CreateSingleThreadTaskRunner(
        kReadTraits, base::SingleThreadTaskRunnerThreadMode::DEDICATED)
        ->PostTaskAndReplyWithResult(
            FROM_HERE, base::BindOnce(&ReadProfile, source.source_path, items),
            base::BindOnce(&WriteProfile, std::move(bridge), std::move(host),
                           base::WrapRefCounted(writer), profile->GetWeakPtr(),
                           items, source.importer_name));
    return true;
  }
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
