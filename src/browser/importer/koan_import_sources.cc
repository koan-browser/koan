// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_import_sources.h"

#include <sys/stat.h>

#include <algorithm>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <utility>

#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/files/file.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/json/values_util.h"
#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/synchronization/lock.h"
#include "base/thread_annotations.h"
#include "base/time/time.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/common/ini_parser.h"
#include "components/sessions/core/session_constants.h"
#include "koan/browser/importer/koan_imported_spaces.h"
#include "koan/browser/koan_switches.h"

namespace koan::importer {

namespace {

using user_data_importer::SourceProfile;

// The enum's range must still hold kChromiumImporterType (its largest value
// sets the range), and no upstream value may be it.
static_assert(user_data_importer::TYPE_BOOKMARKS_FILE >= 4);
static_assert(user_data_importer::TYPE_FIREFOX != kChromiumImporterType &&
              user_data_importer::TYPE_BOOKMARKS_FILE != kChromiumImporterType);
// Koan's Spaces item is none of upstream's.
static_assert(user_data_importer::ALL < kSpacesImportItem);
static_assert(kSpacesImportItem < kSpaceProfilesNote);
static_assert(kSpaceProfilesNote < kSettingsImportItem);
static_assert(kSpaceProfilesNote < kOpenTabsImportItem);
static_assert(kSpaceProfilesNote < kExtensionsImportItem);

#if BUILDFLAG(IS_MAC)
// Zen first: Koan is for people leaving Zen and Arc (#348). Data folders and
// keychain items as the browsers' own (Zen's ChromeMigrationUtils patch for
// Arc and Dia).
constexpr KnownBrowser kBrowsers[] = {
    {.name = u"Zen",
     .engine = Engine::kGecko,
     .data_dir = "zen",
     .bundle_id = "app.zen-browser.zen",
     .zen_sessions = true},
    {.name = u"Arc",
     .engine = Engine::kChromium,
     .data_dir = "Arc/User Data",
     .bundle_id = "company.thebrowser.Browser",
     .keychain_service = "Arc Safe Storage",
     .keychain_account = "Arc",
     .arc_sidebar = true},
    {.name = u"Dia",
     .engine = Engine::kChromium,
     .data_dir = "Dia/User Data",
     .bundle_id = "company.thebrowser.dia",
     .keychain_service = "Dia Safe Storage",
     .keychain_account = "Dia"},
    {.name = u"Google Chrome",
     .engine = Engine::kChromium,
     .data_dir = "Google/Chrome",
     .bundle_id = "com.google.Chrome",
     .keychain_service = "Chrome Safe Storage",
     .keychain_account = "Chrome"},
    {.name = u"Brave",
     .engine = Engine::kChromium,
     .data_dir = "BraveSoftware/Brave-Browser",
     .bundle_id = "com.brave.Browser",
     .keychain_service = "Brave Safe Storage",
     .keychain_account = "Brave"},
    {.name = u"Microsoft Edge",
     .engine = Engine::kChromium,
     .data_dir = "Microsoft Edge",
     .bundle_id = "com.microsoft.edgemac",
     .keychain_service = "Microsoft Edge Safe Storage",
     .keychain_account = "Microsoft Edge"},
    {.name = u"Vivaldi",
     .engine = Engine::kChromium,
     .data_dir = "Vivaldi",
     .bundle_id = "com.vivaldi.Vivaldi",
     .keychain_service = "Vivaldi Safe Storage",
     .keychain_account = "Vivaldi"},
    {.name = u"Chromium",
     .engine = Engine::kChromium,
     .data_dir = "Chromium",
     .bundle_id = "org.chromium.Chromium",
     .keychain_service = "Chromium Safe Storage",
     .keychain_account = "Chromium"},
    // Helium (#607): ungoogled-chromium with its own folder and key
    // (helium-macos change-product-dir-name.patch, change-keychain-name.patch;
    // its bundle id from helium's change-chromium-branding.patch).
    {.name = u"Helium",
     .engine = Engine::kChromium,
     .data_dir = "net.imput.helium",
     .bundle_id = "net.imput.helium",
     .keychain_service = "Helium Storage Key",
     .keychain_account = "Helium"},
    {.name = u"Floorp",
     .engine = Engine::kGecko,
     .data_dir = "Floorp",
     .bundle_id = "one.ablaze.floorp"},
    {.name = u"LibreWolf",
     .engine = Engine::kGecko,
     .data_dir = "librewolf",
     .bundle_id = "org.librewolf.librewolf"},
    {.name = u"Waterfox",
     .engine = Engine::kGecko,
     .data_dir = "Waterfox",
     .bundle_id = "net.waterfox.waterfox"},
};

#else
// Linux (#493): the same browsers but Arc and Dia (none on Linux), and
// Firefox, which Chromium finds too but not in Koan's Flatpak (its XDG
// folder is the sandbox's there). Under the home folder: each one's native
// folder, then its Flatpak's (~/.var/app/<app id>, with the app's
// XDG_CONFIG_HOME at config/); a Firefox-based one's folder also where
// Firefox 147 and later make new profiles ($XDG_CONFIG_HOME). Every folder
// here is in Koan's Flatpak finish-args, read-only
// (flatpak/dev.koan.Koan.yml): scripts/tests/test_flatpak_import_paths.py
// keeps the two the same.
constexpr KnownBrowser Gecko(std::u16string_view name,
                             std::string_view data_dir,
                             std::string_view app_id,
                             std::string_view icon_names,
                             bool zen_sessions = false) {
  return {.name = name,
          .engine = Engine::kGecko,
          .data_dir = data_dir,
          .bundle_id = app_id,
          .icon_names = icon_names,
          .zen_sessions = zen_sessions};
}

// A Chromium-based browser and its keyring names (its own
// freedesktop_secret_key_provider.h: Brave's patch renames them; Edge's and
// Vivaldi's closed builds keep Chromium's and Chrome's, as the tools that
// read their keys on Linux use).
constexpr KnownBrowser ChromiumBased(std::u16string_view name,
                                     std::string_view data_dir,
                                     std::string_view app_id,
                                     std::string_view icon_names,
                                     std::string_view key_name,
                                     std::string_view secret_application,
                                     std::string_view kwallet_folder) {
  return {.name = name,
          .engine = Engine::kChromium,
          .data_dir = data_dir,
          .bundle_id = app_id,
          .icon_names = icon_names,
          .keychain_service = key_name,
          .secret_application = secret_application,
          .kwallet_folder = kwallet_folder};
}

constexpr KnownBrowser kBrowsers[] = {
    Gecko(u"Zen", ".zen", "app.zen_browser.zen", "zen-browser zen", true),
    Gecko(u"Zen",
          ".config/zen",
          "app.zen_browser.zen",
          "zen-browser zen",
          true),
    Gecko(u"Zen",
          ".var/app/app.zen_browser.zen/.zen",
          "app.zen_browser.zen",
          "zen-browser zen",
          true),
    Gecko(u"Zen",
          ".var/app/app.zen_browser.zen/config/zen",
          "app.zen_browser.zen",
          "zen-browser zen",
          true),
    ChromiumBased(u"Google Chrome",
                  ".config/google-chrome",
                  "com.google.Chrome",
                  "google-chrome",
                  "Chrome Safe Storage",
                  "chrome",
                  "Chrome Keys"),
    ChromiumBased(u"Google Chrome",
                  ".var/app/com.google.Chrome/config/google-chrome",
                  "com.google.Chrome",
                  "google-chrome",
                  "Chrome Safe Storage",
                  "chrome",
                  "Chrome Keys"),
    ChromiumBased(u"Brave",
                  ".config/BraveSoftware/Brave-Browser",
                  "com.brave.Browser",
                  "brave-browser",
                  "Brave Safe Storage",
                  "brave",
                  "Brave Keys"),
    ChromiumBased(
        u"Brave",
        ".var/app/com.brave.Browser/config/BraveSoftware/Brave-Browser",
        "com.brave.Browser",
        "brave-browser",
        "Brave Safe Storage",
        "brave",
        "Brave Keys"),
    ChromiumBased(u"Microsoft Edge",
                  ".config/microsoft-edge",
                  "com.microsoft.Edge",
                  "microsoft-edge",
                  "Chromium Safe Storage",
                  "chromium",
                  "Chromium Keys"),
    ChromiumBased(u"Microsoft Edge",
                  ".var/app/com.microsoft.Edge/config/microsoft-edge",
                  "com.microsoft.Edge",
                  "microsoft-edge",
                  "Chromium Safe Storage",
                  "chromium",
                  "Chromium Keys"),
    ChromiumBased(u"Vivaldi",
                  ".config/vivaldi",
                  "com.vivaldi.Vivaldi",
                  "vivaldi",
                  "Chrome Safe Storage",
                  "chrome",
                  "Chrome Keys"),
    ChromiumBased(u"Vivaldi",
                  ".var/app/com.vivaldi.Vivaldi/config/vivaldi",
                  "com.vivaldi.Vivaldi",
                  "vivaldi",
                  "Chrome Safe Storage",
                  "chrome",
                  "Chrome Keys"),
    ChromiumBased(u"Chromium",
                  ".config/chromium",
                  "org.chromium.Chromium",
                  "chromium",
                  "Chromium Safe Storage",
                  "chromium",
                  "Chromium Keys"),
    ChromiumBased(u"Chromium",
                  ".var/app/org.chromium.Chromium/config/chromium",
                  "org.chromium.Chromium",
                  "chromium",
                  "Chromium Safe Storage",
                  "chromium",
                  "Chromium Keys"),
    // Helium (#607): its folder from helium-linux's
    // change-chromium-branding.patch (the AppImage and the .deb alike; it has
    // no Flatpak), its app id that patch's RDN, its icon "helium". It keeps
    // Chromium's keyring names (no patch of Helium's renames them).
    ChromiumBased(u"Helium",
                  ".config/net.imput.helium",
                  "net.imput.helium",
                  "helium",
                  "Chromium Safe Storage",
                  "chromium",
                  "Chromium Keys"),
    Gecko(u"Floorp", ".floorp", "one.ablaze.floorp", "floorp"),
    Gecko(u"Floorp", ".config/floorp", "one.ablaze.floorp", "floorp"),
    Gecko(u"Floorp",
          ".var/app/one.ablaze.floorp/.floorp",
          "one.ablaze.floorp",
          "floorp"),
    Gecko(u"Floorp",
          ".var/app/one.ablaze.floorp/config/floorp",
          "one.ablaze.floorp",
          "floorp"),
    Gecko(u"LibreWolf",
          ".librewolf",
          "io.gitlab.librewolf-community",
          "librewolf"),
    Gecko(u"LibreWolf",
          ".config/librewolf",
          "io.gitlab.librewolf-community",
          "librewolf"),
    Gecko(u"LibreWolf",
          ".var/app/io.gitlab.librewolf-community/.librewolf",
          "io.gitlab.librewolf-community",
          "librewolf"),
    Gecko(u"LibreWolf",
          ".var/app/io.gitlab.librewolf-community/config/librewolf",
          "io.gitlab.librewolf-community",
          "librewolf"),
    Gecko(u"Waterfox", ".waterfox", "net.waterfox.waterfox", "waterfox"),
    Gecko(u"Waterfox", ".config/waterfox", "net.waterfox.waterfox", "waterfox"),
    Gecko(u"Waterfox",
          ".var/app/net.waterfox.waterfox/.waterfox",
          "net.waterfox.waterfox",
          "waterfox"),
    Gecko(u"Waterfox",
          ".var/app/net.waterfox.waterfox/config/waterfox",
          "net.waterfox.waterfox",
          "waterfox"),
    // Where Chromium's firefox_importer_utils_linux.cc looks, the Snap's too.
    Gecko(u"Firefox",
          ".config/mozilla/firefox",
          "org.mozilla.firefox",
          "firefox"),
    Gecko(u"Firefox", ".mozilla/firefox", "org.mozilla.firefox", "firefox"),
    Gecko(u"Firefox",
          "snap/firefox/common/.mozilla/firefox",
          "org.mozilla.firefox",
          "firefox"),
    Gecko(u"Firefox",
          ".var/app/org.mozilla.firefox/.mozilla/firefox",
          "org.mozilla.firefox",
          "firefox"),
    Gecko(u"Firefox",
          ".var/app/org.mozilla.firefox/config/mozilla/firefox",
          "org.mozilla.firefox",
          "firefox"),
};
#endif

// What Chromium's Firefox importer brings: on macOS no passwords
// (importer_list.cc: NSS can't be loaded there); on Linux passwords too,
// decrypted with NSS from the profile's key4.db, as upstream offers for
// Firefox.
constexpr uint16_t kGeckoServices = user_data_importer::HISTORY |
                                    user_data_importer::FAVORITES |
                                    user_data_importer::AUTOFILL_FORM_DATA
#if !BUILDFLAG(IS_MAC)
                                    | user_data_importer::PASSWORDS
#endif
    ;

// A Chromium-based browser's saved passwords need its Safe Storage key: from
// the keychain (macOS) or the keyring (Linux; without it, only those saved
// without a keyring), or a test's key file. Its search engines and form
// entries are in its Web Data (#607); its settings in its Preferences and
// Web Data (#647). Its cookies (the same key) and site storage keep the user
// signed in (#644; upstream's unused COOKIES item).
constexpr uint16_t kChromiumServices =
    user_data_importer::HISTORY | user_data_importer::FAVORITES |
    user_data_importer::COOKIES | user_data_importer::PASSWORDS |
    user_data_importer::SEARCH_ENGINES |
    user_data_importer::AUTOFILL_FORM_DATA | kSettingsImportItem;

// A profiles.ini or a Local State is far smaller.
constexpr size_t kMaxProfileListBytes = 16 * 1024 * 1024;

base::Time LastModified(const base::FilePath& path) {
  base::File::Info info;
  return base::GetFileInfo(path, &info) ? info.last_modified : base::Time();
}

// Whether a Chromium profile has a session file (its last session's open
// windows and tabs, #646).
bool HasSessionFile(const base::FilePath& profile_dir) {
  return !base::FileEnumerator(
              profile_dir.Append(sessions::kSessionsDirectory),
              /*recursive=*/false, base::FileEnumerator::FILES,
              base::FilePath::StringType(sessions::kSessionFileNamePrefix) +
                  FILE_PATH_LITERAL("_*"))
              .Next()
              .empty();
}

// A profile folder's data file whose time says when it was last used, or
// empty if it has no data to import.
base::FilePath DataFileOf(Engine engine, const base::FilePath& profile_dir) {
  static constexpr const char* kGeckoFiles[] = {"places.sqlite"};
  static constexpr const char* kChromiumFiles[] = {"History", "Bookmarks"};
  const base::span<const char* const> files =
      engine == Engine::kGecko ? base::span<const char* const>(kGeckoFiles)
                               : base::span<const char* const>(kChromiumFiles);
  for (const char* file : files) {
    base::FilePath path = profile_dir.AppendASCII(file);
    if (base::PathExists(path)) {
      return path;
    }
  }
  return base::FilePath();
}

struct Preferred {
  base::Lock lock;
  std::optional<std::pair<user_data_importer::ImporterType, base::FilePath>>
      source GUARDED_BY(lock);
};

Preferred& GetPreferred() {
  static base::NoDestructor<Preferred> preferred;
  return *preferred;
}

}  // namespace

base::span<const KnownBrowser> KnownBrowsers() {
  return kBrowsers;
}

bool ReadRegularFile(const base::FilePath& path,
                     size_t max_size,
                     std::string& contents) {
  base::stat_wrapper_t info;
  if (base::File::Stat(path, &info) != 0 || !S_ISREG(info.st_mode) ||
      static_cast<uint64_t>(info.st_size) > max_size) {
    return false;
  }
  return base::ReadFileToStringWithMaxSize(path, &contents, max_size);
}

bool HasTestRoot() {
  return base::CommandLine::ForCurrentProcess()->HasSwitch(
      switches::kImportTestRoot);
}

base::FilePath SearchRoot() {
  if (HasTestRoot()) {
    return base::CommandLine::ForCurrentProcess()->GetSwitchValuePath(
        switches::kImportTestRoot);
  }
#if BUILDFLAG(IS_MAC)
  // ~/Library/Application Support (as firefox_importer_utils_mac.mm).
  base::FilePath app_data;
  if (base::PathService::Get(base::DIR_APP_DATA, &app_data)) {
    return app_data;
  }
#else
  // The home folder, as firefox_importer_utils_linux.cc (Flatpak keeps it).
  base::FilePath home;
  if (base::PathService::Get(base::DIR_HOME, &home)) {
    return home;
  }
#endif
  return base::FilePath();
}

const KnownBrowser* FindBrowser(const base::FilePath& root,
                                const base::FilePath& profile_dir) {
  if (root.empty()) {
    return nullptr;
  }
  for (const KnownBrowser& browser : kBrowsers) {
    const base::FilePath data_dir = root.AppendASCII(browser.data_dir);
    if (browser.engine == Engine::kGecko
            ? data_dir.IsParent(profile_dir)
            : profile_dir.DirName() == data_dir || profile_dir == data_dir) {
      return &browser;
    }
  }
  return nullptr;
}

bool IsChromiumProfileSource(const SourceProfile& source) {
  return source.importer_type == kChromiumImporterType;
}

bool IsAllProfilesPath(const base::FilePath& path) {
  const base::FilePath root = SearchRoot();
  const KnownBrowser* browser = FindBrowser(root, path);
  return browser && browser->engine == Engine::kChromium &&
         path == root.AppendASCII(browser->data_dir);
}

std::string_view BundleIdOf(const SourceProfile& source) {
#if BUILDFLAG(IS_MAC)
  if (source.importer_type == user_data_importer::TYPE_SAFARI) {
    return "com.apple.Safari";
  }
#endif
  if (source.importer_type == user_data_importer::TYPE_BOOKMARKS_FILE) {
    return std::string_view();
  }
  if (const KnownBrowser* browser =
          FindBrowser(SearchRoot(), source.source_path)) {
    return browser->bundle_id;
  }
  return source.importer_type == user_data_importer::TYPE_FIREFOX
             ? "org.mozilla.firefox"
             : std::string_view();
}

std::vector<ProfileDir> ParseProfilesIni(const std::string& ini,
                                         const base::FilePath& ini_dir) {
  DictionaryValueINIParser parser;
  parser.Parse(ini);

  // The default: the profile an [Install<hash>] section names (the one that
  // install uses), else the one marked Default=1.
  std::optional<std::string> install_default;
  std::optional<std::string> marked_default;
  std::vector<std::pair<int, const base::DictValue*>> sections;
  for (const auto [name, value] : parser.root()) {
    const base::DictValue* section = value.GetIfDict();
    if (!section) {
      continue;
    }
    int number = 0;
    if (name.starts_with("Install")) {
      if (const std::string* path = section->FindString("Default");
          path && !install_default) {
        install_default = *path;
      }
    } else if (name.starts_with("Profile") &&
               base::StringToInt(std::string_view(name).substr(7), &number) &&
               section->FindString("Path")) {
      sections.emplace_back(number, section);
    }
  }
  std::ranges::stable_sort(sections, {}, [](const auto& s) { return s.first; });

  std::vector<ProfileDir> profiles;
  for (const auto& [number, section] : sections) {
    const std::string& path = *section->FindString("Path");
    const std::string* relative = section->FindString("IsRelative");
    const std::string* name = section->FindString("Name");
    const std::string* is_default = section->FindString("Default");
    if (!marked_default && is_default && *is_default == "1") {
      marked_default = path;
    }
    ProfileDir profile;
    // IsRelative=1: under profiles.ini's folder; else an absolute path.
    profile.path = relative && *relative == "1"
                       ? ini_dir.Append(base::FilePath::FromUTF8Unsafe(path))
                       : base::FilePath::FromUTF8Unsafe(path);
    if (name) {
      profile.name = base::UTF8ToUTF16(*name);
    }
    profiles.push_back(std::move(profile));
  }

  const std::optional<std::string>& default_path =
      install_default ? install_default : marked_default;
  if (default_path) {
    const auto matches = [&](const auto& s) {
      return *s.second->FindString("Path") == *default_path;
    };
    if (const auto it = std::ranges::find_if(sections, matches);
        it != sections.end()) {
      const size_t index = static_cast<size_t>(it - sections.begin());
      std::rotate(profiles.begin(), profiles.begin() + index,
                  profiles.begin() + index + 1);
    }
  }
  return profiles;
}

std::vector<ProfileDir> ParseLocalState(std::string_view json,
                                        const base::FilePath& user_data_dir) {
  std::vector<std::string> order;
  // Kept for the whole function: `info_cache` points into it.
  const std::optional<base::DictValue> local_state =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  const base::DictValue* info_cache = nullptr;
  if (local_state) {
    if (const base::DictValue* profile = local_state->FindDict("profile")) {
      info_cache = profile->FindDict("info_cache");
      if (const std::string* last_used = profile->FindString("last_used")) {
        order.push_back(*last_used);
      }
      if (const base::ListValue* profiles_order =
              profile->FindList("profiles_order")) {
        for (const base::Value& dir : *profiles_order) {
          if (dir.is_string()) {
            order.push_back(dir.GetString());
          }
        }
      }
    }
  }
  if (info_cache) {
    for (const auto [dir, value] : *info_cache) {
      order.push_back(dir);
    }
  }
  if (order.empty()) {
    order.push_back("Default");
  }

  std::vector<ProfileDir> profiles;
  for (const std::string& dir : order) {
    // A folder name only, never a path out of the user data folder.
    if (dir.empty() || dir.find('/') != std::string::npos || dir == "." ||
        dir == ".." || std::ranges::any_of(profiles, [&](const ProfileDir& p) {
          return p.path.BaseName().AsUTF8Unsafe() == dir;
        })) {
      continue;
    }
    ProfileDir profile;
    profile.path = user_data_dir.Append(base::FilePath::FromUTF8Unsafe(dir));
    if (const base::DictValue* info =
            info_cache ? info_cache->FindDict(dir) : nullptr) {
      if (const std::string* name = info->FindString("name")) {
        profile.name = base::UTF8ToUTF16(*name);
      }
      profile.default_name =
          info->FindBool("is_using_default_name").value_or(false);
    }
    profiles.push_back(std::move(profile));
  }
  return profiles;
}

std::vector<ProfileDir> ChromiumProfilesWithData(
    const base::FilePath& user_data_dir) {
  std::string local_state;
  // Without a Local State (or unreadable), "Default".
  if (!ReadRegularFile(user_data_dir.AppendASCII("Local State"),
                       kMaxProfileListBytes, local_state)) {
    local_state.clear();
  }
  std::vector<ProfileDir> profiles =
      ParseLocalState(local_state, user_data_dir);
  std::erase_if(profiles, [](const ProfileDir& profile) {
    return DataFileOf(Engine::kChromium, profile.path).empty();
  });
  return profiles;
}

std::vector<SourceProfile> DetectSourceProfiles(const base::FilePath& root,
                                                const std::string& locale) {
  if (root.empty()) {
    return {};
  }
  struct Found {
    std::u16string_view name;
    base::Time last_used;
    std::vector<SourceProfile> sources;
    // A Chromium-based browser's: its data folder and table row, unless its
    // profiles are in several (Linux: native and Flatpak), where no one
    // folder holds them all for "All profiles".
    raw_ptr<const KnownBrowser> browser = nullptr;
    base::FilePath data_dir;
  };
  std::vector<Found> found;
  for (const KnownBrowser& browser : kBrowsers) {
    const base::FilePath data_dir = root.AppendASCII(browser.data_dir);
    std::vector<ProfileDir> profiles;
    std::string contents;
    if (browser.engine == Engine::kGecko) {
      if (ReadRegularFile(data_dir.AppendASCII("profiles.ini"),
                          kMaxProfileListBytes, contents)) {
        profiles = ParseProfilesIni(contents, data_dir);
      }
    } else if (base::DirectoryExists(data_dir)) {
      // Without a Local State (or unreadable), "Default".
      if (!ReadRegularFile(data_dir.AppendASCII("Local State"),
                           kMaxProfileListBytes, contents)) {
        contents.clear();
      }
      profiles = ParseLocalState(contents, data_dir);
    }

    Found entry;
    for (ProfileDir& profile : profiles) {
      const base::FilePath data_file = DataFileOf(browser.engine, profile.path);
      if (data_file.empty()) {
        continue;
      }
      entry.last_used = std::max(entry.last_used, LastModified(data_file));
      SourceProfile source;
      source.importer_name = std::u16string(browser.name);
      source.profile = std::move(profile.name);
      source.source_path = profile.path;
      source.locale = locale;
      if (browser.engine == Engine::kGecko) {
        source.importer_type = user_data_importer::TYPE_FIREFOX;
        source.services_supported = kGeckoServices;
        if (browser.zen_sessions &&
            base::PathExists(
                source.source_path.AppendASCII(kZenSessionsFile))) {
          source.services_supported |= kSpacesImportItem;
        }
      } else {
        source.importer_type = kChromiumImporterType;
        source.services_supported = kChromiumServices;
        // Its extensions (#645).
        source.services_supported |= kExtensionsImportItem;
        if (browser.arc_sidebar &&
            base::PathExists(data_dir.DirName().AppendASCII(kArcSidebarFile))) {
          source.services_supported |= kSpacesImportItem;
        }
        // Its open tabs (#646); Arc's are its Spaces'.
        if (!browser.arc_sidebar && HasSessionFile(source.source_path)) {
          source.services_supported |= kOpenTabsImportItem;
        }
      }
      entry.sources.push_back(std::move(source));
    }
    if (entry.sources.empty()) {
      continue;
    }
    if (browser.arc_sidebar) {
      // Arc keeps its Spaces and pinned tabs beside "User Data".
      entry.last_used = std::max(
          entry.last_used,
          LastModified(data_dir.DirName().AppendASCII(kArcSidebarFile)));
    }
    if (browser.engine == Engine::kChromium) {
      entry.browser = &browser;
      entry.data_dir = data_dir;
    }
    // A browser found in several folders (Linux: native and Flatpak) is
    // listed once, its profiles together.
    const auto it = std::ranges::find(found, browser.name, &Found::name);
    if (it == found.end()) {
      entry.name = browser.name;
      found.push_back(std::move(entry));
      continue;
    }
    it->last_used = std::max(it->last_used, entry.last_used);
    std::ranges::move(entry.sources, std::back_inserter(it->sources));
    it->browser = nullptr;
  }
  for (Found& entry : found) {
    if (entry.browser && entry.sources.size() > 1) {
      // Every profile in one run, first (Zen's "All profiles"; Arc's since
      // #481, every Chromium-based browser's since #631): all their
      // bookmarks (a folder each), history and passwords (one key), which
      // Koan's profiles share anyway; Arc's Spaces each in its profile, and
      // the others' profiles as a Space each, in its profile (#607).
      SourceProfile all = entry.sources[0];
      all.profile = kAllProfilesName;
      all.source_path = entry.data_dir;
      if (!entry.browser->arc_sidebar) {
        // Another browser's profiles as Koan's, a Space each (#607); their
        // logins don't come along.
        all.services_supported |= kSpacesImportItem | kSpaceProfilesNote;
        // Every profile's open tabs (#646), if any has some.
        for (const SourceProfile& source : entry.sources) {
          all.services_supported |=
              source.services_supported & kOpenTabsImportItem;
        }
      }
      entry.sources.insert(entry.sources.begin(), std::move(all));
      if (entry.browser->arc_sidebar) {
        for (SourceProfile& source : entry.sources) {
          source.services_supported |= kSpaceProfilesNote;
        }
      }
    }
    if (entry.sources.size() == 1) {
      // One profile: no name to tell it from others.
      entry.sources[0].profile.clear();
    }
  }
  std::ranges::stable_sort(found, std::ranges::greater(), &Found::last_used);

  std::vector<SourceProfile> sources;
  for (Found& entry : found) {
    std::ranges::move(entry.sources, std::back_inserter(sources));
  }
  return sources;
}

void AddSourceProfiles(const std::string& locale,
                       std::vector<SourceProfile>& profiles) {
  std::vector<SourceProfile> koan = DetectSourceProfiles(SearchRoot(), locale);
  // Upstream's copy of a profile Koan lists too (Linux: Firefox's).
  std::erase_if(profiles, [&](const SourceProfile& profile) {
    return std::ranges::any_of(koan, [&](const SourceProfile& source) {
      return source.importer_type == profile.importer_type &&
             source.source_path == profile.source_path;
    });
  });
  profiles.insert(profiles.begin(), std::make_move_iterator(koan.begin()),
                  std::make_move_iterator(koan.end()));
  MovePreferredSourceFirst(profiles);
#if BUILDFLAG(IS_LINUX)
  LoadAppIcons(profiles);
#endif
}

void SetPreferredSource(const SourceProfile& source) {
  Preferred& preferred = GetPreferred();
  base::AutoLock lock(preferred.lock);
  preferred.source.emplace(source.importer_type, source.source_path);
}

void MovePreferredSourceFirst(std::vector<SourceProfile>& profiles) {
  std::optional<std::pair<user_data_importer::ImporterType, base::FilePath>>
      source;
  {
    Preferred& preferred = GetPreferred();
    base::AutoLock lock(preferred.lock);
    source = preferred.source;
  }
  if (!source) {
    return;
  }
  const auto it = std::ranges::find_if(profiles, [&](const SourceProfile& p) {
    return p.importer_type == source->first && p.source_path == source->second;
  });
  if (it != profiles.end()) {
    std::rotate(profiles.begin(), it, it + 1);
  }
}

base::DictValue SavedImportSource(const SourceProfile& source) {
  const KnownBrowser* browser = FindBrowser(SearchRoot(), source.source_path);
  const std::string_view engine = IsChromiumProfileSource(source) ? "chromium"
                                  : browser && browser->engine == Engine::kGecko
                                      ? "gecko"
                                      : "other";
  return base::DictValue()
      .Set("engine", engine)
      .Set("importer_type", static_cast<int>(source.importer_type))
      .Set("path", base::FilePathToValue(source.source_path))
      .Set("all_profiles", IsChromiumProfileSource(source) &&
                               IsAllProfilesPath(source.source_path))
      .Set("name", source.importer_name)
      .Set("profile", source.profile);
}

std::optional<size_t> FindSavedImportSource(
    const base::DictValue& saved,
    base::span<const SourceProfile> sources) {
  const std::optional<int> type = saved.FindInt("importer_type");
  const std::optional<base::FilePath> path =
      base::ValueToFilePath(saved.Find("path"));
  if (!type || !path || path->empty()) {
    return std::nullopt;
  }
  for (size_t i = 0; i < sources.size(); ++i) {
    if (static_cast<int>(sources[i].importer_type) == *type &&
        sources[i].source_path == *path) {
      return i;
    }
  }
  return std::nullopt;
}

}  // namespace koan::importer
