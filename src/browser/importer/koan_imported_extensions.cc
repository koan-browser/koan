// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_imported_extensions.h"

#include <algorithm>
#include <array>
#include <memory>
#include <utility>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/json/json_reader.h"
#include "base/json/values_util.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "third_party/leveldatabase/env_chromium.h"
#include "third_party/leveldatabase/src/include/leveldb/db.h"
#include "third_party/leveldatabase/src/include/leveldb/iterator.h"
#include "url/gurl.h"

namespace koan::importer {

namespace {

// ManifestLocation (extensions/common/mojom/manifest.mojom), as prefs keep
// it: the ones Koan doesn't bring, and an unpacked one, which it lists.
constexpr int kLocationUnpacked = 4;
constexpr int kLocationComponent = 5;
constexpr int kLocationExternalPolicyDownload = 7;
constexpr int kLocationCommandLine = 8;
constexpr int kLocationExternalPolicy = 9;
constexpr int kLocationExternalComponent = 10;

// Extension::InitFromValueFlags.
constexpr int kFromWebstoreFlag = 1 << 3;
constexpr int kWasInstalledByDefaultFlag = 1 << 7;

// disable_reason::DisableReason values that are Chromium's, not the user's:
// a reload, a failed install verification, a missing Safe Browsing
// allowlist entry, corruption repair, a reinstall and the Manifest V2
// phase-out, which Koan undoes (#643).
constexpr int kChromiumDisableReasons =
    (1 << 2) | (1 << 8) | (1 << 10) | (1 << 19) | (1 << 20) | (1 << 23);

// The Chrome Web Store's update URL (extension_urls::kChromeWebstoreUpdateURL).
constexpr std::string_view kWebstoreUpdateHost = "clients2.google.com";
constexpr std::string_view kWebstoreUpdatePath = "/service/update2/crx";

// Bigger prefs or manifests are not another browser's.
constexpr size_t kMaxPrefsBytes = 64 * 1024 * 1024;
constexpr size_t kMaxManifestBytes = 4 * 1024 * 1024;

constexpr auto kUBlockUserSettings = std::to_array<std::string_view>({
    "advancedUserEnabled",
    "alwaysDetachLogger",
    "autoUpdate",
    "cloudStorageEnabled",
    "cnameUncloakEnabled",
    "collapseBlocked",
    "colorBlindFriendly",
    "contextMenuEnabled",
    "uiAccentCustom",
    "uiAccentCustom0",
    "uiTheme",
    "externalLists",
    "firewallPaneMinimized",
    "hyperlinkAuditingDisabled",
    "ignoreGenericCosmeticFilters",
    "importedLists",
    "largeMediaSize",
    "parseAllABPHideFilters",
    "popupPanelSections",
    "prefetchingDisabled",
    "requestLogMaxEntries",
    "showIconBadge",
    "suspendUntilListsAreLoaded",
    "tooltipsDisabled",
    "userFiltersTrusted",
    "webrtcIPAddressHidden",
});

// uBO's other storage keys a backup comes from or a restore writes.
constexpr char kUBlockSelectedLists[] = "selectedFilterLists";
constexpr char kUBlockHiddenSettings[] = "hiddenSettings";
constexpr char kUBlockWhitelist[] = "netWhitelist";
constexpr char kUBlockUserFilters[] = "user-filters";
constexpr char kUBlockVersion[] = "version";
constexpr char kUBlockLastRestore[] = "lastRestoreFile";
constexpr auto kUBlockRules = std::to_array<const char*>(
    {"dynamicFilteringString", "urlFilteringString", "hostnameSwitchesString"});

bool IsExtensionId(std::string_view id) {
  return id.size() == 32 &&
         std::ranges::all_of(id, [](char c) { return c >= 'a' && c <= 'p'; });
}

bool IsUBlock(std::string_view id) {
  return id == kStoreUBlockOriginId || id == kHeliumUBlockOriginId;
}

std::optional<base::DictValue> ReadJsonDict(const base::FilePath& file,
                                            size_t max_size) {
  std::string json;
  if (!base::ReadFileToStringWithMaxSize(file, &json, max_size)) {
    return std::nullopt;
  }
  return base::JSONReader::ReadDict(json, base::JSON_PARSE_CHROMIUM_EXTENSIONS);
}

std::vector<std::string> Strings(const base::ListValue* list) {
  std::vector<std::string> out;
  if (list) {
    for (const base::Value& value : *list) {
      if (value.is_string()) {
        out.push_back(value.GetString());
      }
    }
  }
  return out;
}

std::vector<std::string> Lines(std::string_view text) {
  return base::SplitString(text, "\n", base::TRIM_WHITESPACE,
                           base::SPLIT_WANT_NONEMPTY);
}

ImportedExtension FromEntry(const std::string& id,
                            const base::DictValue& entry,
                            std::string name,
                            const std::vector<std::string>& pinned,
                            const base::FilePath& profile_dir) {
  ImportedExtension extension;
  extension.id = id;
  extension.name = std::move(name);
  extension.enabled = WasEnabled(entry);
  extension.incognito = entry.FindBool("incognito").value_or(false);
  extension.file_access = entry.FindBool("newAllowFileAccess").value_or(false);
  extension.withhold_hosts =
      entry.FindBool("withholding_permissions").value_or(false);
  if (const base::DictValue* granted =
          entry.FindDict("runtime_granted_permissions")) {
    for (const char* key : {"explicit_host", "scriptable_host"}) {
      for (std::string& host : Strings(granted->FindList(key))) {
        if (!std::ranges::contains(extension.granted_hosts, host)) {
          extension.granted_hosts.push_back(std::move(host));
        }
      }
    }
  }
  extension.pinned = std::ranges::contains(pinned, id);
  extension.profile_dir = profile_dir;
  return extension;
}

// Copies `from` (a folder) to `to` if `from` is one and `to` doesn't exist.
void CopyIfMissing(const base::FilePath& from, const base::FilePath& to) {
  if (!base::DirectoryExists(from) || base::PathExists(to) ||
      !base::CreateDirectory(to.DirName())) {
    return;
  }
  const base::FilePath partial = to.AddExtensionASCII("koan-import");
  base::DeletePathRecursively(partial);
  // Never through a link out of the other browser's folder.
  if (!base::CopyDirectoryNoFollow(from, partial, /*recursive=*/true) ||
      !base::Move(partial, to)) {
    LOG(WARNING) << "Koan import: couldn't copy " << from.BaseName();
    base::DeletePathRecursively(partial);
  }
}

}  // namespace

ImportedExtension::ImportedExtension() = default;
ImportedExtension::ImportedExtension(ImportedExtension&&) = default;
ImportedExtension& ImportedExtension::operator=(ImportedExtension&&) = default;
ImportedExtension::~ImportedExtension() = default;

ImportedExtensions::ImportedExtensions() = default;
ImportedExtensions::ImportedExtensions(ImportedExtensions&&) = default;
ImportedExtensions& ImportedExtensions::operator=(ImportedExtensions&&) =
    default;
ImportedExtensions::~ImportedExtensions() = default;

SourceExtensionPrefs::SourceExtensionPrefs() = default;
SourceExtensionPrefs::SourceExtensionPrefs(SourceExtensionPrefs&&) = default;
SourceExtensionPrefs& SourceExtensionPrefs::operator=(SourceExtensionPrefs&&) =
    default;
SourceExtensionPrefs::~SourceExtensionPrefs() = default;

SourceExtensionPrefs ParseExtensionPrefs(std::string_view preferences,
                                         std::string_view secure_preferences) {
  SourceExtensionPrefs out;
  for (std::string_view json : {preferences, secure_preferences}) {
    std::optional<base::DictValue> prefs =
        base::JSONReader::ReadDict(json, base::JSON_PARSE_CHROMIUM_EXTENSIONS);
    if (!prefs) {
      continue;
    }
    if (const base::DictValue* settings =
            prefs->FindDictByDottedPath("extensions.settings")) {
      for (const auto [id, entry] : *settings) {
        if (!entry.is_dict()) {
          continue;
        }
        if (base::DictValue* existing = out.settings.FindDict(id)) {
          existing->Merge(entry.GetDict().Clone());
        } else {
          out.settings.Set(id, entry.GetDict().Clone());
        }
      }
    }
    for (std::string& id :
         Strings(prefs->FindListByDottedPath("extensions.pinned_extensions"))) {
      if (!std::ranges::contains(out.pinned, id)) {
        out.pinned.push_back(std::move(id));
      }
    }
  }
  return out;
}

ExtensionManifestInfo ManifestInfoOf(const base::DictValue& manifest,
                                     std::string_view messages) {
  ExtensionManifestInfo info;
  if (const std::string* name = manifest.FindString("name")) {
    info.name = *name;
  }
  // "__MSG_appName__": the default locale's message (Chromium matches
  // message names in any case).
  if (info.name.size() > 7 && info.name.starts_with("__MSG_") &&
      info.name.ends_with("__")) {
    const std::string key =
        base::ToLowerASCII(info.name.substr(6, info.name.size() - 8));
    if (std::optional<base::DictValue> dict = base::JSONReader::ReadDict(
            messages, base::JSON_PARSE_CHROMIUM_EXTENSIONS)) {
      for (const auto [message_key, value] : *dict) {
        const std::string* message =
            value.is_dict() ? value.GetDict().FindString("message") : nullptr;
        if (message && base::ToLowerASCII(message_key) == key) {
          info.name = *message;
          break;
        }
      }
    }
  }
  info.theme = manifest.contains("theme");
  info.app = manifest.contains("app");
  if (const std::string* update_url = manifest.FindString("update_url")) {
    info.update_url = *update_url;
  }
  return info;
}

base::FilePath ExtensionDirOf(const base::DictValue& entry,
                              const base::FilePath& profile_dir) {
  const std::string* path = entry.FindString("path");
  if (!path || path->empty()) {
    return base::FilePath();
  }
  const base::FilePath dir = base::FilePath::FromUTF8Unsafe(*path);
  if (dir.IsAbsolute()) {
    return dir;
  }
  // "<id>/<version>", never out of the Extensions folder.
  if (dir.ReferencesParent()) {
    return base::FilePath();
  }
  return profile_dir.AppendASCII("Extensions").Append(dir);
}

bool WasEnabled(const base::DictValue& entry) {
  int reasons = 0;
  if (const base::ListValue* list = entry.FindList("disable_reasons")) {
    for (const base::Value& reason : *list) {
      if (reason.is_int()) {
        reasons |= reason.GetInt();
      }
    }
  } else if (std::optional<int> bits = entry.FindInt("disable_reasons")) {
    reasons = *bits;
  }
  if (reasons) {
    return (reasons & ~kChromiumDisableReasons) == 0;
  }
  // Before disable_reasons, "state" 0 was off.
  return entry.FindInt("state").value_or(1) != 0;
}

ImportedExtensions ClassifyExtensions(
    const SourceExtensionPrefs& prefs,
    const std::map<std::string, ExtensionManifestInfo>& manifests,
    const base::FilePath& profile_dir) {
  ImportedExtensions out;
  for (const auto [id, value] : prefs.settings) {
    const base::DictValue& entry = value.GetDict();
    const std::optional<int> location = entry.FindInt("location");
    // Leftovers of a removed extension have no location.
    if (!IsExtensionId(id) || !location) {
      continue;
    }
    const auto manifest = manifests.find(id);
    std::string name =
        manifest != manifests.end() && !manifest->second.name.empty()
            ? manifest->second.name
            : id;
    if (IsUBlock(id)) {
      if (!out.ublock) {
        out.ublock =
            FromEntry(id, entry, std::move(name), prefs.pinned, profile_dir);
      }
      continue;
    }
    const int flags = entry.FindInt("creation_flags").value_or(0);
    if (*location == kLocationComponent ||
        *location == kLocationExternalComponent ||
        *location == kLocationExternalPolicyDownload ||
        *location == kLocationExternalPolicy ||
        *location == kLocationCommandLine ||
        entry.FindBool("was_installed_by_default").value_or(false) ||
        entry.FindBool("was_installed_by_oem").value_or(false) ||
        (flags & kWasInstalledByDefaultFlag) ||
        (manifest != manifests.end() && manifest->second.theme)) {
      continue;
    }
    const GURL update_url(manifest != manifests.end()
                              ? manifest->second.update_url
                              : std::string());
    const bool from_store =
        entry.FindBool("from_webstore").value_or(false) ||
        (flags & kFromWebstoreFlag) ||
        (update_url.is_valid() && update_url.host() == kWebstoreUpdateHost &&
         update_url.path() == kWebstoreUpdatePath);
    if (*location == kLocationUnpacked || !from_store ||
        (manifest != manifests.end() && manifest->second.app)) {
      out.not_brought.push_back(std::move(name));
      continue;
    }
    out.store.push_back(
        FromEntry(id, entry, std::move(name), prefs.pinned, profile_dir));
  }
  // The pinned ones in the toolbar's order, then the others by name.
  const auto pin_index = [&](const ImportedExtension& extension) {
    return static_cast<size_t>(std::ranges::find(prefs.pinned, extension.id) -
                               prefs.pinned.begin());
  };
  std::ranges::stable_sort(
      out.store, [&](const ImportedExtension& a, const ImportedExtension& b) {
        if (pin_index(a) != pin_index(b)) {
          return pin_index(a) < pin_index(b);
        }
        return base::ToLowerASCII(a.name) < base::ToLowerASCII(b.name);
      });
  std::ranges::sort(out.not_brought);
  return out;
}

base::span<const std::string_view> UBlockUserSettingNames() {
  return kUBlockUserSettings;
}

std::set<std::string> UBlockStorageKeys() {
  std::set<std::string> keys(kUBlockUserSettings.begin(),
                             kUBlockUserSettings.end());
  keys.insert({kUBlockSelectedLists, kUBlockHiddenSettings, kUBlockWhitelist,
               kUBlockUserFilters, kUBlockVersion, kUBlockLastRestore});
  keys.insert(kUBlockRules.begin(), kUBlockRules.end());
  return keys;
}

base::DictValue UBlockBackup(const base::DictValue& storage) {
  base::DictValue backup;
  if (const std::string* version = storage.FindString(kUBlockVersion)) {
    backup.Set("version", *version);
  }
  base::DictValue user_settings;
  for (std::string_view name : kUBlockUserSettings) {
    if (const base::Value* value = storage.Find(name)) {
      user_settings.Set(name, value->Clone());
    }
  }
  backup.Set("userSettings", std::move(user_settings));
  if (const base::ListValue* lists = storage.FindList(kUBlockSelectedLists)) {
    backup.Set("selectedFilterLists", lists->Clone());
  }
  if (const base::DictValue* hidden = storage.FindDict(kUBlockHiddenSettings)) {
    backup.Set("hiddenSettings", hidden->Clone());
  }
  // The trusted sites: a list since uBO 1.20, a string before.
  if (const base::ListValue* list = storage.FindList(kUBlockWhitelist)) {
    backup.Set("whitelist", list->Clone());
  } else if (const std::string* text = storage.FindString(kUBlockWhitelist)) {
    base::ListValue lines;
    for (std::string& line : Lines(*text)) {
      lines.Append(std::move(line));
    }
    backup.Set("whitelist", std::move(lines));
  }
  for (const char* rules : kUBlockRules) {
    if (const std::string* text = storage.FindString(rules)) {
      backup.Set(rules, *text);
    }
  }
  if (const std::string* filters = storage.FindString(kUBlockUserFilters)) {
    base::ListValue lines;
    for (const std::string_view line : base::SplitStringPiece(
             *filters, "\n", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL)) {
      lines.Append(line);
    }
    backup.Set("userFilters", std::move(lines));
  }
  return backup;
}

base::DictValue UBlockStorageFromBackup(const base::DictValue& backup,
                                        std::string_view restore_file,
                                        double now_ms) {
  base::DictValue storage;
  if (const base::DictValue* user_settings = backup.FindDict("userSettings")) {
    for (const auto [name, value] : *user_settings) {
      storage.Set(name, value.Clone());
    }
  }
  if (const base::DictValue* hidden = backup.FindDict("hiddenSettings")) {
    storage.Set(kUBlockHiddenSettings, hidden->Clone());
  }
  if (const base::ListValue* list = backup.FindList("whitelist")) {
    storage.Set(kUBlockWhitelist, list->Clone());
  } else if (const std::string* text = backup.FindString("netWhitelist")) {
    base::ListValue lines;
    for (std::string& line : Lines(*text)) {
      lines.Append(std::move(line));
    }
    storage.Set(kUBlockWhitelist, std::move(lines));
  }
  for (const char* rules : kUBlockRules) {
    if (const std::string* text = backup.FindString(rules)) {
      storage.Set(rules, *text);
    }
  }
  std::string filters;
  if (const base::ListValue* lines = backup.FindList("userFilters")) {
    filters = base::JoinString(Strings(lines), "\n");
  } else if (const std::string* text = backup.FindString("userFilters")) {
    filters = *text;
  }
  // uBO's saveUserFilters() keeps them trimmed.
  filters = std::string(base::TrimWhitespaceASCII(filters, base::TRIM_ALL));
  if (!filters.empty()) {
    storage.Set(kUBlockUserFilters, filters);
  }
  if (const base::ListValue* lists = backup.FindList("selectedFilterLists")) {
    storage.Set(kUBlockSelectedLists, lists->Clone());
  }
  storage.Set("lastRestoreFile", restore_file);
  storage.Set("lastRestoreTime", now_ms);
  storage.Set("lastBackupFile", "");
  storage.Set("lastBackupTime", 0);
  return storage;
}

bool IsPendingExpired(const ImportedExtension& extension, base::Time now) {
  return !extension.pending_since.is_null() &&
         now - extension.pending_since > kPendingExtensionExpiry;
}

bool IsUntouchedUBlock(const base::DictValue& storage,
                       std::string_view assets_json) {
  // Restored before, or the user's own filters or settings.
  const std::string* restored = storage.FindString(kUBlockLastRestore);
  const std::string* filters = storage.FindString(kUBlockUserFilters);
  const base::DictValue* hidden = storage.FindDict(kUBlockHiddenSettings);
  if ((restored && !restored->empty()) ||
      (filters &&
       !base::TrimWhitespaceASCII(*filters, base::TRIM_ALL).empty()) ||
      (hidden && !hidden->empty()) ||
      std::ranges::any_of(kUBlockUserSettings, [&](std::string_view name) {
        return storage.contains(name);
      })) {
    return false;
  }
  // Trusted sites: uBO's own are "<scheme>-scheme" directives.
  std::vector<std::string> trusted;
  if (const base::ListValue* list = storage.FindList(kUBlockWhitelist)) {
    trusted = Strings(list);
  } else if (const std::string* text = storage.FindString(kUBlockWhitelist)) {
    trusted = Lines(*text);
  }
  if (std::ranges::any_of(trusted, [](const std::string& line) {
        return !line.ends_with("-scheme");
      })) {
    return false;
  }
  // Rules: uBO's defaults only (behind-the-scene ones, its two switches).
  const auto rules = [&](const char* key) {
    const std::string* text = storage.FindString(key);
    return text ? Lines(*text) : std::vector<std::string>();
  };
  if (std::ranges::any_of(rules("dynamicFilteringString"),
                          [](const std::string& line) {
                            return !line.starts_with("behind-the-scene ");
                          }) ||
      !rules("urlFilteringString").empty() ||
      std::ranges::any_of(rules("hostnameSwitchesString"),
                          [](const std::string& line) {
                            return line !=
                                       "no-large-media: behind-the-scene "
                                       "false" &&
                                   line != "no-csp-reports: * true";
                          })) {
    return false;
  }
  // Lists: those uBO picks by itself, and all of them.
  std::optional<base::DictValue> assets = base::JSONReader::ReadDict(
      assets_json, base::JSON_PARSE_CHROMIUM_EXTENSIONS);
  const base::ListValue* selected = storage.FindList(kUBlockSelectedLists);
  if (!assets || !selected) {
    return true;
  }
  const std::vector<std::string> lists = Strings(selected);
  for (const auto [key, value] : *assets) {
    const base::DictValue* entry = value.GetIfDict();
    const std::string* content = entry ? entry->FindString("content") : nullptr;
    if (!content || *content != "filters") {
      continue;
    }
    const bool by_default = !entry->FindBool("off").value_or(false);
    const bool regional = entry->FindString("lang") != nullptr;
    const bool on = std::ranges::contains(lists, key);
    if ((by_default && !on) || (on && !by_default && !regional)) {
      return false;
    }
  }
  // A list assets.json doesn't have (an imported one).
  return std::ranges::all_of(lists, [&](const std::string& key) {
    return key == kUBlockUserFilters || assets->FindDict(key);
  });
}

base::DictValue PendingExtensionToDict(const ImportedExtension& extension) {
  base::ListValue hosts;
  for (const std::string& host : extension.granted_hosts) {
    hosts.Append(host);
  }
  base::DictValue dict;
  dict.Set("id", extension.id);
  dict.Set("name", extension.name);
  dict.Set("enabled", extension.enabled);
  dict.Set("incognito", extension.incognito);
  dict.Set("file_access", extension.file_access);
  dict.Set("withhold_hosts", extension.withhold_hosts);
  dict.Set("granted_hosts", std::move(hosts));
  dict.Set("pinned", extension.pinned);
  dict.Set("profile_dir", extension.profile_dir.AsUTF8Unsafe());
  if (!extension.ublock_backup.empty()) {
    dict.Set("ublock_backup", extension.ublock_backup.Clone());
  }
  dict.Set("pending_since", base::TimeToValue(extension.pending_since));
  return dict;
}

std::optional<ImportedExtension> PendingExtensionFromDict(
    const base::DictValue& dict) {
  const std::string* id = dict.FindString("id");
  if (!id || !IsExtensionId(*id)) {
    return std::nullopt;
  }
  ImportedExtension extension;
  extension.id = *id;
  if (const std::string* name = dict.FindString("name")) {
    extension.name = *name;
  }
  extension.enabled = dict.FindBool("enabled").value_or(true);
  extension.incognito = dict.FindBool("incognito").value_or(false);
  extension.file_access = dict.FindBool("file_access").value_or(false);
  extension.withhold_hosts = dict.FindBool("withhold_hosts").value_or(false);
  extension.granted_hosts = Strings(dict.FindList("granted_hosts"));
  extension.pinned = dict.FindBool("pinned").value_or(false);
  if (const std::string* dir = dict.FindString("profile_dir")) {
    extension.profile_dir = base::FilePath::FromUTF8Unsafe(*dir);
  }
  if (const base::DictValue* backup = dict.FindDict("ublock_backup")) {
    extension.ublock_backup = backup->Clone();
  }
  // An entry without one is from before expiries: from now on.
  extension.pending_since =
      base::ValueToTime(dict.Find("pending_since")).value_or(base::Time());
  if (extension.pending_since.is_null()) {
    extension.pending_since = base::Time::Now();
  }
  return extension;
}

std::u16string ExtensionImportSummary(
    size_t brought,
    base::span<const std::string> pending,
    base::span<const std::string> not_in_store,
    base::span<const std::string> not_brought,
    base::span<const std::string> welcome_closed) {
  std::vector<std::u16string> parts;
  if (brought) {
    parts.push_back(
        base::StrCat({u"Brought ", base::NumberToString16(brought),
                      brought == 1 ? u" extension." : u" extensions."}));
  }
  const auto names = [](base::span<const std::string> list) {
    std::vector<std::u16string> out;
    for (const std::string& name : list) {
      out.push_back(base::UTF8ToUTF16(name));
    }
    return base::JoinString(out, u", ");
  };
  if (!pending.empty()) {
    parts.push_back(base::StrCat({u"Still to come: ", names(pending),
                                  u" (Koan tries again when it next "
                                  u"starts)."}));
  }
  if (!not_in_store.empty()) {
    parts.push_back(
        base::StrCat({u"Not brought (not in the Chrome Web Store): ",
                      names(not_in_store), u"."}));
  }
  if (!not_brought.empty()) {
    parts.push_back(base::StrCat({u"Not brought: ", names(not_brought), u"."}));
  }
  if (!welcome_closed.empty()) {
    parts.push_back(base::StrCat(
        {u"Closed the tabs ", names(welcome_closed), u" opened on install."}));
  }
  return base::JoinString(parts, u" ");
}

std::optional<base::DictValue> ReadExtensionStorage(
    const base::FilePath& dir,
    const std::optional<std::set<std::string>>& keys) {
  if (!base::DirectoryExists(dir)) {
    return std::nullopt;
  }
  // LevelDB writes to the folder it opens (its lock, log and compactions):
  // a copy, never the other browser's.
  base::ScopedTempDir temp;
  const base::FilePath copy = temp.CreateUniqueTempDir()
                                  ? temp.GetPath().AppendASCII("storage")
                                  : base::FilePath();
  if (copy.empty() ||
      !base::CopyDirectoryNoFollow(dir, copy, /*recursive=*/false)) {
    return std::nullopt;
  }
  leveldb_env::Options options;
  options.create_if_missing = false;
  std::unique_ptr<leveldb::DB> db;
  if (!leveldb_env::OpenDB(options, copy.AsUTF8Unsafe(), &db).ok()) {
    return std::nullopt;
  }
  base::DictValue values;
  std::unique_ptr<leveldb::Iterator> it(
      db->NewIterator(leveldb::ReadOptions()));
  for (it->SeekToFirst(); it->Valid(); it->Next()) {
    std::string key = it->key().ToString();
    if (keys && !keys->contains(key)) {
      continue;
    }
    std::optional<base::Value> value = base::JSONReader::Read(
        std::string_view(it->value().data(), it->value().size()),
        base::JSON_PARSE_CHROMIUM_EXTENSIONS);
    if (value) {
      values.Set(key, std::move(*value));
    }
  }
  return values;
}

ImportedExtensions ReadExtensions(const base::FilePath& source_profile_dir) {
  std::string preferences;
  std::string secure_preferences;
  base::ReadFileToStringWithMaxSize(
      source_profile_dir.AppendASCII("Preferences"), &preferences,
      kMaxPrefsBytes);
  base::ReadFileToStringWithMaxSize(
      source_profile_dir.AppendASCII("Secure Preferences"), &secure_preferences,
      kMaxPrefsBytes);
  const SourceExtensionPrefs prefs =
      ParseExtensionPrefs(preferences, secure_preferences);
  std::map<std::string, ExtensionManifestInfo> manifests;
  for (const auto [id, value] : prefs.settings) {
    const base::DictValue& entry = value.GetDict();
    const base::FilePath dir = ExtensionDirOf(entry, source_profile_dir);
    // The installed copy's manifest, else the one prefs keep (component and
    // unpacked extensions).
    std::optional<base::DictValue> manifest =
        dir.empty()
            ? std::nullopt
            : ReadJsonDict(dir.AppendASCII("manifest.json"), kMaxManifestBytes);
    if (!manifest) {
      if (const base::DictValue* kept = entry.FindDict("manifest")) {
        manifest = kept->Clone();
      }
    }
    if (!manifest) {
      continue;
    }
    std::string messages;
    if (const std::string* locale = manifest->FindString("default_locale");
        locale && !dir.empty() && base::IsStringASCII(*locale) &&
        locale->find_first_of("/\\.") == std::string::npos) {
      base::ReadFileToStringWithMaxSize(dir.AppendASCII("_locales")
                                            .AppendASCII(*locale)
                                            .AppendASCII("messages.json"),
                                        &messages, kMaxManifestBytes);
    }
    manifests.emplace(id, ManifestInfoOf(*manifest, messages));
  }
  ImportedExtensions extensions =
      ClassifyExtensions(prefs, manifests, source_profile_dir);
  if (extensions.ublock) {
    std::optional<base::DictValue> storage = ReadExtensionStorage(
        source_profile_dir.AppendASCII("Local Extension Settings")
            .AppendASCII(extensions.ublock->id),
        UBlockStorageKeys());
    // Nothing read, nothing to restore (koan_extension_import.cc then leaves
    // Koan's uBO as it is).
    if (storage && !storage->empty()) {
      extensions.ublock->ublock_backup = UBlockBackup(*storage);
    }
  }
  return extensions;
}

void CopyExtensionStorage(const base::FilePath& source_profile_dir,
                          const base::FilePath& target_profile_dir,
                          base::span<const std::string> ids) {
  if (source_profile_dir.empty() || source_profile_dir == target_profile_dir) {
    return;
  }
  for (const std::string& id : ids) {
    if (!IsExtensionId(id)) {
      continue;
    }
    for (const char* dir :
         {"Local Extension Settings", "Sync Extension Settings"}) {
      CopyIfMissing(source_profile_dir.AppendASCII(dir).AppendASCII(id),
                    target_profile_dir.AppendASCII(dir).AppendASCII(id));
    }
    // Its default IndexedDB bucket, at IndexedDB's own path for it.
    for (const char* suffix : {".indexeddb.leveldb", ".indexeddb.blob"}) {
      const std::string name =
          base::StrCat({"chrome-extension_", id, "_0", suffix});
      CopyIfMissing(
          source_profile_dir.AppendASCII("IndexedDB").AppendASCII(name),
          target_profile_dir.AppendASCII("IndexedDB").AppendASCII(name));
    }
  }
}

}  // namespace koan::importer
