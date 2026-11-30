// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_imported_extensions.h"

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/strings/strcat.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/leveldatabase/env_chromium.h"
#include "third_party/leveldatabase/src/include/leveldb/db.h"
#include "third_party/leveldatabase/src/include/leveldb/write_batch.h"

namespace koan::importer {

namespace {

// Extension ids: 32 letters a-p.
constexpr char kDarkReader[] = "eimadpbcbfnmbkopoojfekhnkhdbieeh";
constexpr char kBitwarden[] = "nngceckbapebfimnlniiiahkandclblb";
constexpr char kOffByUser[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
constexpr char kOffForMv2[] = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
constexpr char kUnpacked[] = "cccccccccccccccccccccccccccccccc";
constexpr char kEdgeStore[] = "dddddddddddddddddddddddddddddddd";
constexpr char kComponent[] = "eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee";
constexpr char kPolicy[] = "ffffffffffffffffffffffffffffffff";
constexpr char kDefault[] = "gggggggggggggggggggggggggggggggg";
constexpr char kTheme[] = "hhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhh";
constexpr char kLeftover[] = "iiiiiiiiiiiiiiiiiiiiiiiiiiiiiiii";

void Write(const base::FilePath& file, std::string_view contents) {
  ASSERT_TRUE(base::CreateDirectory(file.DirName()));
  ASSERT_TRUE(base::WriteFile(file, contents));
}

// A LevelDB folder as Chromium's value store writes chrome.storage: each
// key's value as JSON.
void WriteStorage(const base::FilePath& dir, const base::DictValue& values) {
  ASSERT_TRUE(base::CreateDirectory(dir.DirName()));
  leveldb_env::Options options;
  options.create_if_missing = true;
  std::unique_ptr<leveldb::DB> db;
  ASSERT_TRUE(leveldb_env::OpenDB(options, dir.AsUTF8Unsafe(), &db).ok());
  leveldb::WriteBatch batch;
  for (const auto [key, value] : values) {
    batch.Put(key, base::WriteJson(value).value_or(""));
  }
  ASSERT_TRUE(db->Write(leveldb::WriteOptions(), &batch).ok());
}

std::vector<base::FilePath> FilesIn(const base::FilePath& dir) {
  std::vector<base::FilePath> files;
  base::FileEnumerator it(dir, /*recursive=*/true, base::FileEnumerator::FILES);
  for (base::FilePath file = it.Next(); !file.empty(); file = it.Next()) {
    files.push_back(file);
  }
  std::ranges::sort(files);
  return files;
}

// A Helium-like profile's Preferences: Dark Reader pinned, from the store,
// Incognito, site access on click with one site; Bitwarden pinned first;
// one the user turned off; one Chromium turned off for Manifest V2; an
// unpacked one, one from Edge's store, Helium's own (component), a policy
// one, a default one, a theme, Helium's uBlock Origin and a leftover.
std::string Preferences() {
  return base::StrCat({R"({"extensions": {
    "pinned_extensions": [")",
                       kBitwarden,
                       R"(", ")",
                       kDarkReader,
                       R"("],
    "settings": {
      ")",
                       kDarkReader,
                       R"(": {"location": 1, "from_webstore": true,
        "path": ")",
                       kDarkReader,
                       R"(/4.9.96_0", "incognito": true,
        "withholding_permissions": true,
        "runtime_granted_permissions": {
          "explicit_host": ["https://example.com/*"],
          "scriptable_host": ["https://example.com/*", "https://koan.dev/*"]},
        "disable_reasons": []},
      ")",
                       kBitwarden,
                       R"(": {"location": 1, "creation_flags": 9,
        "path": ")",
                       kBitwarden,
                       R"(/2025.1.0_0", "newAllowFileAccess": true},
      ")",
                       kOffByUser,
                       R"(": {"location": 1, "from_webstore": true,
        "disable_reasons": [1], "manifest": {"name": "Off"}},
      ")",
                       kOffForMv2,
                       R"(": {"location": 1, "from_webstore": true,
        "disable_reasons": [8388608], "manifest": {"name": "Mv2"}},
      ")",
                       kUnpacked,
                       R"(": {"location": 4, "path": "/home/me/dev/ext",
        "manifest": {"name": "My own"}},
      ")",
                       kEdgeStore,
                       R"(": {"location": 1,
        "manifest": {"name": "Edge only",
          "update_url": "https://edge.microsoft.com/extensionwebstorebase/v1/crx"}},
      ")",
                       kComponent,
                       R"(": {"location": 5,
        "manifest": {"name": "Helium's own"}},
      ")",
                       kPolicy,
                       R"(": {"location": 9, "from_webstore": true,
        "manifest": {"name": "Policy"}},
      ")",
                       kDefault,
                       R"(": {"location": 1, "from_webstore": true,
        "was_installed_by_default": true, "manifest": {"name": "Default"}},
      ")",
                       kTheme,
                       R"(": {"location": 1, "from_webstore": true,
        "manifest": {"name": "Dark theme", "theme": {}}},
      ")",
                       kHeliumUBlockOriginId,
                       R"(": {"location": 5,
        "disable_reasons": [], "manifest": {"name": "uBlock Origin"}},
      ")",
                       kLeftover,
                       R"(": {"incognito_preferences": {}}
    }}})"});
}

std::map<std::string, ExtensionManifestInfo> Manifests() {
  std::map<std::string, ExtensionManifestInfo> manifests;
  manifests[kDarkReader] = {.name = "Dark Reader"};
  manifests[kBitwarden] = {.name = "Bitwarden"};
  manifests[kOffByUser] = {.name = "Off"};
  manifests[kOffForMv2] = {.name = "Mv2"};
  manifests[kUnpacked] = {.name = "My own"};
  manifests[kEdgeStore] = {
      .name = "Edge only",
      .update_url = "https://edge.microsoft.com/extensionwebstorebase/v1/crx"};
  manifests[kTheme] = {.name = "Dark theme", .theme = true};
  manifests[kHeliumUBlockOriginId] = {.name = "uBlock Origin"};
  return manifests;
}

const ImportedExtension* Find(const ImportedExtensions& extensions,
                              std::string_view id) {
  for (const ImportedExtension& extension : extensions.store) {
    if (extension.id == id) {
      return &extension;
    }
  }
  return nullptr;
}

TEST(KoanImportedExtensionsTest, ParsesPrefsAndSecurePrefs) {
  // Chrome keeps some keys in Secure Preferences: merged per extension.
  const SourceExtensionPrefs prefs = ParseExtensionPrefs(
      base::StrCat({R"({"extensions": {"pinned_extensions": [")", kDarkReader,
                    R"("], "settings": {")", kDarkReader,
                    R"(": {"incognito": true}}}})"}),
      base::StrCat({R"({"extensions": {"settings": {")", kDarkReader,
                    R"(": {"location": 1, "from_webstore": true}, ")",
                    kBitwarden, R"(": {"location": 1}}}})"}));
  ASSERT_EQ(2u, prefs.settings.size());
  const base::DictValue* dark_reader = prefs.settings.FindDict(kDarkReader);
  ASSERT_TRUE(dark_reader);
  EXPECT_EQ(true, dark_reader->FindBool("incognito"));
  EXPECT_EQ(1, dark_reader->FindInt("location"));
  EXPECT_EQ(std::vector<std::string>{kDarkReader}, prefs.pinned);
  // Broken or missing files: nothing.
  EXPECT_TRUE(ParseExtensionPrefs("{", "").settings.empty());
}

TEST(KoanImportedExtensionsTest, ClassifiesWhatToBring) {
  const base::FilePath profile_dir(FILE_PATH_LITERAL("/src/Default"));
  const ImportedExtensions extensions = ClassifyExtensions(
      ParseExtensionPrefs(Preferences(), ""), Manifests(), profile_dir);

  // The store's: pinned ones in the toolbar's order, then by name.
  ASSERT_EQ(4u, extensions.store.size());
  EXPECT_EQ(kBitwarden, extensions.store[0].id);
  EXPECT_EQ(kDarkReader, extensions.store[1].id);
  EXPECT_EQ("Mv2", extensions.store[2].name);
  EXPECT_EQ("Off", extensions.store[3].name);

  const ImportedExtension* dark_reader = Find(extensions, kDarkReader);
  ASSERT_TRUE(dark_reader);
  EXPECT_EQ("Dark Reader", dark_reader->name);
  EXPECT_TRUE(dark_reader->enabled);
  EXPECT_TRUE(dark_reader->incognito);
  EXPECT_FALSE(dark_reader->file_access);
  EXPECT_TRUE(dark_reader->pinned);
  EXPECT_TRUE(dark_reader->withhold_hosts);
  EXPECT_EQ(
      (std::vector<std::string>{"https://example.com/*", "https://koan.dev/*"}),
      dark_reader->granted_hosts);
  EXPECT_EQ(profile_dir, dark_reader->profile_dir);

  // From the store by its creation flags.
  const ImportedExtension* bitwarden = Find(extensions, kBitwarden);
  ASSERT_TRUE(bitwarden);
  EXPECT_TRUE(bitwarden->file_access);
  EXPECT_FALSE(bitwarden->withhold_hosts);

  // Off by the user stays off; off for Manifest V2 comes on (#643).
  EXPECT_FALSE(Find(extensions, kOffByUser)->enabled);
  EXPECT_TRUE(Find(extensions, kOffForMv2)->enabled);
  EXPECT_FALSE(Find(extensions, kOffForMv2)->pinned);

  // Named in the summary: unpacked, and from Edge's store.
  EXPECT_EQ((std::vector<std::string>{"Edge only", "My own"}),
            extensions.not_brought);

  // Helium's uBlock Origin, for Koan's built-in one.
  ASSERT_TRUE(extensions.ublock);
  EXPECT_EQ(kHeliumUBlockOriginId, extensions.ublock->id);
  EXPECT_TRUE(extensions.ublock->enabled);

  // Skipped: component, policy, default-installed, theme, leftovers.
  for (const char* id : {kComponent, kPolicy, kDefault, kTheme, kLeftover}) {
    EXPECT_FALSE(Find(extensions, id)) << id;
  }
}

TEST(KoanImportedExtensionsTest, StoreUBlockOriginMapsToo) {
  const ImportedExtensions extensions = ClassifyExtensions(
      ParseExtensionPrefs(
          base::StrCat({R"({"extensions": {"settings": {")",
                        kStoreUBlockOriginId,
                        R"(": {"location": 1, "from_webstore": true,
                           "disable_reasons": [8388608]}}}})"}),
          ""),
      {}, base::FilePath());
  EXPECT_TRUE(extensions.store.empty());
  ASSERT_TRUE(extensions.ublock);
  EXPECT_EQ(kStoreUBlockOriginId, extensions.ublock->id);
  // Chrome turned it off for Manifest V2, not the user.
  EXPECT_TRUE(extensions.ublock->enabled);
}

TEST(KoanImportedExtensionsTest, WasEnabled) {
  const auto enabled = [](std::string_view json) {
    return WasEnabled(*base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC));
  };
  EXPECT_TRUE(enabled(R"({})"));
  EXPECT_TRUE(enabled(R"({"disable_reasons": []})"));
  EXPECT_FALSE(enabled(R"({"disable_reasons": [1]})"));
  EXPECT_FALSE(enabled(R"({"disable_reasons": [8388608, 2]})"));
  EXPECT_TRUE(enabled(R"({"disable_reasons": [8388608, 4]})"));
  // Before the list: a bit field, and "state".
  EXPECT_FALSE(enabled(R"({"disable_reasons": 1})"));
  EXPECT_TRUE(enabled(R"({"disable_reasons": 8388608, "state": 0})"));
  EXPECT_FALSE(enabled(R"({"state": 0})"));
  EXPECT_TRUE(enabled(R"({"state": 1})"));
}

TEST(KoanImportedExtensionsTest, ManifestInfo) {
  const base::DictValue manifest =
      *base::JSONReader::ReadDict(R"({"name": "__MSG_extName__",
          "default_locale": "en", "update_url":
          "https://clients2.google.com/service/update2/crx"})",
                                  base::JSON_PARSE_RFC);
  // Message names in any case, as Chromium.
  ExtensionManifestInfo info =
      ManifestInfoOf(manifest, R"({"EXTNAME": {"message": "Dark Reader"}})");
  EXPECT_EQ("Dark Reader", info.name);
  EXPECT_FALSE(info.theme);
  EXPECT_FALSE(info.app);
  EXPECT_EQ("https://clients2.google.com/service/update2/crx", info.update_url);
  // No messages: the placeholder.
  EXPECT_EQ("__MSG_extName__", ManifestInfoOf(manifest, "").name);
  EXPECT_TRUE(
      ManifestInfoOf(*base::JSONReader::ReadDict(
                         R"({"name": "T", "theme": {}})", base::JSON_PARSE_RFC),
                     "")
          .theme);
}

TEST(KoanImportedExtensionsTest, ExtensionDir) {
  const base::FilePath profile(FILE_PATH_LITERAL("/src/Default"));
  const auto dir = [&](std::string_view json) {
    return ExtensionDirOf(
        *base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC), profile);
  };
  EXPECT_EQ(profile.AppendASCII("Extensions/abc/1.0_0"),
            dir(R"({"path": "abc/1.0_0"})"));
  EXPECT_EQ(base::FilePath(FILE_PATH_LITERAL("/opt/helium/resources/ublock")),
            dir(R"({"path": "/opt/helium/resources/ublock"})"));
  EXPECT_TRUE(dir(R"({"path": "../../etc"})").empty());
  EXPECT_TRUE(dir(R"({})").empty());
}

// uBO's storage as uBO 1.6x keeps it: changed user settings as top-level
// keys, its lists, rules and filters, and its filter cache beside them.
base::DictValue UBlockStorage() {
  return *base::JSONReader::ReadDict(R"({
      "advancedUserEnabled": true,
      "importedLists": ["https://example.com/list.txt"],
      "selectedFilterLists": ["user-filters", "ublock-filters", "easylist",
                              "https://example.com/list.txt"],
      "hiddenSettings": {"autoUpdatePeriod": 2},
      "netWhitelist": ["chrome-extension-scheme", "trusted.example"],
      "dynamicFilteringString": "* ads.example * block",
      "hostnameSwitchesString": "no-popups: example.com true",
      "user-filters": "example.com##.ad\nexample.org##.banner",
      "version": "1.77.0",
      "cache/compiled/easylist": "UOSC...",
      "selfie/staticMain": "..."})",
                                     base::JSON_PARSE_RFC);
}

TEST(KoanImportedExtensionsTest, UBlockBackupFromStorage) {
  const base::DictValue backup = UBlockBackup(UBlockStorage());
  EXPECT_EQ("1.77.0", *backup.FindString("version"));
  const base::DictValue* user_settings = backup.FindDict("userSettings");
  ASSERT_TRUE(user_settings);
  EXPECT_EQ(2u, user_settings->size());
  EXPECT_EQ(true, user_settings->FindBool("advancedUserEnabled"));
  EXPECT_EQ(4u, backup.FindList("selectedFilterLists")->size());
  EXPECT_EQ(2, *backup.FindDict("hiddenSettings")->FindInt("autoUpdatePeriod"));
  EXPECT_EQ(2u, backup.FindList("whitelist")->size());
  EXPECT_EQ("* ads.example * block",
            *backup.FindString("dynamicFilteringString"));
  // Not in the storage: left out, so Koan's uBO keeps its default.
  EXPECT_FALSE(backup.Find("urlFilteringString"));
  const base::ListValue* filters = backup.FindList("userFilters");
  ASSERT_TRUE(filters);
  ASSERT_EQ(2u, filters->size());
  EXPECT_EQ("example.org##.banner", (*filters)[1].GetString());
  // Never the cache.
  EXPECT_FALSE(backup.Find("cache/compiled/easylist"));
  EXPECT_FALSE(backup.Find("selfie/staticMain"));
  // The keys the reader needs cover what the backup takes.
  const std::set<std::string> keys = UBlockStorageKeys();
  for (const auto [key, value] : UBlockStorage()) {
    EXPECT_EQ(!key.starts_with("cache/") && !key.starts_with("selfie/"),
              keys.contains(key))
        << key;
  }
}

TEST(KoanImportedExtensionsTest, UBlockOldWhitelistString) {
  const base::DictValue backup = UBlockBackup(*base::JSONReader::ReadDict(
      R"({"netWhitelist": "a.example\n\nb.example\n"})", base::JSON_PARSE_RFC));
  const base::ListValue* list = backup.FindList("whitelist");
  ASSERT_TRUE(list);
  EXPECT_EQ(2u, list->size());
}

TEST(KoanImportedExtensionsTest, UBlockRestoreAsUBlockDoes) {
  const base::DictValue storage = UBlockStorageFromBackup(
      UBlockBackup(UBlockStorage()), "Helium (imported by Koan)", 1234.0);
  EXPECT_EQ(true, storage.FindBool("advancedUserEnabled"));
  EXPECT_EQ(1u, storage.FindList("importedLists")->size());
  EXPECT_EQ(4u, storage.FindList("selectedFilterLists")->size());
  EXPECT_EQ(2u, storage.FindList("netWhitelist")->size());
  EXPECT_EQ(2,
            *storage.FindDict("hiddenSettings")->FindInt("autoUpdatePeriod"));
  EXPECT_EQ("* ads.example * block",
            *storage.FindString("dynamicFilteringString"));
  EXPECT_EQ("no-popups: example.com true",
            *storage.FindString("hostnameSwitchesString"));
  EXPECT_FALSE(storage.Find("urlFilteringString"));
  EXPECT_EQ("example.com##.ad\nexample.org##.banner",
            *storage.FindString("user-filters"));
  EXPECT_EQ("Helium (imported by Koan)",
            *storage.FindString("lastRestoreFile"));
  EXPECT_EQ(1234.0, *storage.FindDouble("lastRestoreTime"));
  // A backup file from uBO's dashboard reads the same.
  const base::DictValue from_file = UBlockStorageFromBackup(
      *base::JSONReader::ReadDict(R"({"userFilters": "  a##.b\n",
          "netWhitelist": "x.example\ny.example"})",
                                  base::JSON_PARSE_RFC),
      "", 0);
  EXPECT_EQ("a##.b", *from_file.FindString("user-filters"));
  EXPECT_EQ(2u, from_file.FindList("netWhitelist")->size());
}

TEST(KoanImportedExtensionsTest, PendingRoundTrip) {
  ImportedExtension extension;
  extension.id = kDarkReader;
  extension.name = "Dark Reader";
  extension.enabled = false;
  extension.incognito = true;
  extension.file_access = true;
  extension.withhold_hosts = true;
  extension.granted_hosts = {"https://example.com/*"};
  extension.pinned = true;
  extension.profile_dir = base::FilePath(FILE_PATH_LITERAL("/src/Default"));
  extension.ublock_backup.Set("userFilters", "a##.b");
  const std::optional<ImportedExtension> back =
      PendingExtensionFromDict(PendingExtensionToDict(extension));
  ASSERT_TRUE(back);
  EXPECT_EQ(extension.id, back->id);
  EXPECT_EQ(extension.name, back->name);
  EXPECT_FALSE(back->enabled);
  EXPECT_TRUE(back->incognito);
  EXPECT_TRUE(back->file_access);
  EXPECT_TRUE(back->withhold_hosts);
  EXPECT_EQ(extension.granted_hosts, back->granted_hosts);
  EXPECT_TRUE(back->pinned);
  EXPECT_EQ(extension.profile_dir, back->profile_dir);
  EXPECT_EQ(extension.ublock_backup, back->ublock_backup);
  EXPECT_FALSE(back->pending_since.is_null());
  EXPECT_FALSE(PendingExtensionFromDict(base::DictValue().Set("id", "x")));
}

TEST(KoanImportedExtensionsTest, Summary) {
  EXPECT_EQ(u"", ExtensionImportSummary(0, {}, {}, {}));
  EXPECT_EQ(u"Brought 1 extension.", ExtensionImportSummary(1, {}, {}, {}));
  const std::vector<std::string> pending = {"uBlock Origin"};
  const std::vector<std::string> not_in_store = {"My own", "Edge only"};
  const std::vector<std::string> not_brought = {"Foo (its install failed)"};
  EXPECT_EQ(
      u"Brought 3 extensions. Still to come: uBlock Origin (Koan tries again "
      u"when it next starts). Not brought (not in the Chrome Web Store): My "
      u"own, Edge only. Not brought: Foo (its install failed).",
      ExtensionImportSummary(3, pending, not_in_store, not_brought));
  const std::vector<std::string> closed = {"Dark Reader"};
  EXPECT_EQ(
      u"Brought 2 extensions. Closed the tabs Dark Reader opened on "
      u"install.",
      ExtensionImportSummary(2, {}, {}, {}, closed));
}

TEST(KoanImportedExtensionsTest, PendingExpires) {
  const base::Time now = base::Time::Now();
  ImportedExtension extension;
  // Being imported now: never.
  EXPECT_FALSE(IsPendingExpired(extension, now));
  extension.pending_since = now - base::Days(13);
  EXPECT_FALSE(IsPendingExpired(extension, now));
  extension.pending_since = now - kPendingExtensionExpiry - base::Minutes(1);
  EXPECT_TRUE(IsPendingExpired(extension, now));
  // A pending entry from before expiries counts from when it is read.
  extension.id = kDarkReader;
  base::DictValue dict = PendingExtensionToDict(extension);
  dict.Remove("pending_since");
  const std::optional<ImportedExtension> old = PendingExtensionFromDict(dict);
  ASSERT_TRUE(old);
  EXPECT_FALSE(IsPendingExpired(*old, now));
}

// uBO's packaged lists, as its assets.json has them (trimmed).
constexpr char kUBlockAssets[] = R"({
    "assets.json": {"content": "internal"},
    "ublock-filters": {"content": "filters", "group": "default"},
    "easylist": {"content": "filters", "group": "ads"},
    "adguard-generic": {"content": "filters", "off": true},
    "DEU-0": {"content": "filters", "off": true, "lang": "de"}})";

base::DictValue UBlockAsSetUp() {
  return *base::JSONReader::ReadDict(R"({
      "selectedFilterLists": ["user-filters", "ublock-filters", "easylist"],
      "netWhitelist": ["chrome-extension-scheme", "moz-extension-scheme"],
      "dynamicFilteringString": "behind-the-scene * * noop",
      "hostnameSwitchesString": "no-large-media: behind-the-scene false",
      "version": "1.68.0"})",
                                     base::JSON_PARSE_RFC);
}

TEST(KoanImportedExtensionsTest, UntouchedUBlock) {
  EXPECT_TRUE(IsUntouchedUBlock(UBlockAsSetUp(), kUBlockAssets));
  EXPECT_TRUE(IsUntouchedUBlock(base::DictValue(), kUBlockAssets));
  // A regional list uBO picks by language: still its own choice.
  base::DictValue regional = UBlockAsSetUp();
  regional.FindList("selectedFilterLists")->Append("DEU-0");
  EXPECT_TRUE(IsUntouchedUBlock(regional, kUBlockAssets));
  // Without assets.json the lists aren't compared.
  base::DictValue lists_changed = UBlockAsSetUp();
  lists_changed.FindList("selectedFilterLists")->Append("adguard-generic");
  EXPECT_TRUE(IsUntouchedUBlock(lists_changed, ""));

  // The user's changes, each on its own.
  const auto changed = [](std::string_view key, base::Value value) {
    base::DictValue storage = UBlockAsSetUp();
    storage.Set(key, std::move(value));
    return !IsUntouchedUBlock(storage, kUBlockAssets);
  };
  EXPECT_TRUE(changed("user-filters", base::Value("example.com##.ad")));
  EXPECT_FALSE(changed("user-filters", base::Value("  \n")));
  EXPECT_TRUE(changed("advancedUserEnabled", base::Value(true)));
  EXPECT_TRUE(
      changed("hiddenSettings", base::Value(base::DictValue().Set("x", 1))));
  EXPECT_TRUE(changed("lastRestoreFile", base::Value("my-backup.txt")));
  EXPECT_TRUE(changed("netWhitelist", base::Value(base::ListValue().Append(
                                          "trusted.example"))));
  EXPECT_TRUE(changed("netWhitelist", base::Value("trusted.example")));
  EXPECT_TRUE(
      changed("dynamicFilteringString", base::Value("* ads.example * block")));
  EXPECT_TRUE(changed("urlFilteringString",
                      base::Value("example.com https://x.example * noop")));
  EXPECT_TRUE(changed("hostnameSwitchesString",
                      base::Value("no-popups: example.com true")));
  // Lists: one off by default turned on, a default one turned off, one of
  // the user's own.
  EXPECT_FALSE(IsUntouchedUBlock(lists_changed, kUBlockAssets));
  base::DictValue default_off = UBlockAsSetUp();
  default_off.FindList("selectedFilterLists")
      ->EraseValue(base::Value("easylist"));
  EXPECT_FALSE(IsUntouchedUBlock(default_off, kUBlockAssets));
  base::DictValue imported = UBlockAsSetUp();
  imported.FindList("selectedFilterLists")
      ->Append("https://example.com/list.txt");
  EXPECT_FALSE(IsUntouchedUBlock(imported, kUBlockAssets));
}

TEST(KoanImportedExtensionsTest, ReadsStorageFromACopy) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath dir = temp.GetPath().AppendASCII("storage");
  WriteStorage(dir, UBlockStorage());
  const std::vector<base::FilePath> files = FilesIn(dir);

  std::optional<base::DictValue> all = ReadExtensionStorage(dir);
  ASSERT_TRUE(all);
  EXPECT_EQ(UBlockStorage(), *all);
  std::optional<base::DictValue> some =
      ReadExtensionStorage(dir, std::set<std::string>{"user-filters"});
  ASSERT_TRUE(some);
  EXPECT_EQ(1u, some->size());
  // The source folder is as it was: read from a copy.
  EXPECT_EQ(files, FilesIn(dir));
  EXPECT_FALSE(ReadExtensionStorage(temp.GetPath().AppendASCII("none")));
}

TEST(KoanImportedExtensionsTest, ReadsAProfile) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath profile = temp.GetPath().AppendASCII("Default");
  Write(profile.AppendASCII("Preferences"), Preferences());
  Write(profile.AppendASCII(base::StrCat(
            {"Extensions/", kDarkReader, "/4.9.96_0/manifest.json"})),
        R"({"name": "__MSG_name__", "default_locale": "en"})");
  Write(
      profile.AppendASCII(base::StrCat(
          {"Extensions/", kDarkReader, "/4.9.96_0/_locales/en/messages.json"})),
      R"({"name": {"message": "Dark Reader"}})");
  WriteStorage(profile.AppendASCII("Local Extension Settings")
                   .AppendASCII(kHeliumUBlockOriginId),
               UBlockStorage());

  const ImportedExtensions extensions = ReadExtensions(profile);
  const ImportedExtension* dark_reader = Find(extensions, kDarkReader);
  ASSERT_TRUE(dark_reader);
  EXPECT_EQ("Dark Reader", dark_reader->name);
  // No manifest found: its id.
  ASSERT_TRUE(Find(extensions, kBitwarden));
  EXPECT_EQ(kBitwarden, Find(extensions, kBitwarden)->name);
  ASSERT_TRUE(extensions.ublock);
  EXPECT_EQ(UBlockBackup(UBlockStorage()), extensions.ublock->ublock_backup);
}

// uBO's storage read but empty: no backup, so Koan's uBO is left alone.
TEST(KoanImportedExtensionsTest, NoUBlockBackupFromEmptyStorage) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath profile = temp.GetPath().AppendASCII("Default");
  Write(profile.AppendASCII("Preferences"), Preferences());
  WriteStorage(profile.AppendASCII("Local Extension Settings")
                   .AppendASCII(kHeliumUBlockOriginId),
               base::DictValue());
  const ImportedExtensions extensions = ReadExtensions(profile);
  ASSERT_TRUE(extensions.ublock);
  EXPECT_TRUE(extensions.ublock->ublock_backup.empty());
}

TEST(KoanImportedExtensionsTest, CopiesStorageOnce) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath from = temp.GetPath().AppendASCII("from");
  const base::FilePath to = temp.GetPath().AppendASCII("to");
  const std::string idb =
      base::StrCat({"IndexedDB/chrome-extension_", kDarkReader,
                    "_0.indexeddb.leveldb/CURRENT"});
  Write(from.AppendASCII(base::StrCat(
            {"Local Extension Settings/", kDarkReader, "/CURRENT"})),
        "from");
  Write(from.AppendASCII(base::StrCat(
            {"Sync Extension Settings/", kDarkReader, "/CURRENT"})),
        "from");
  Write(from.AppendASCII(idb), "from");
  Write(from.AppendASCII(base::StrCat(
            {"Managed Extension Settings/", kDarkReader, "/CURRENT"})),
        "policy");
  // Koan already has its sync storage: kept.
  Write(to.AppendASCII(base::StrCat(
            {"Sync Extension Settings/", kDarkReader, "/CURRENT"})),
        "koan");

  const std::vector<std::string> ids = {kDarkReader, kBitwarden};
  CopyExtensionStorage(from, to, ids);
  std::string contents;
  ASSERT_TRUE(base::ReadFileToString(
      to.AppendASCII(
          base::StrCat({"Local Extension Settings/", kDarkReader, "/CURRENT"})),
      &contents));
  EXPECT_EQ("from", contents);
  ASSERT_TRUE(base::ReadFileToString(
      to.AppendASCII(
          base::StrCat({"Sync Extension Settings/", kDarkReader, "/CURRENT"})),
      &contents));
  EXPECT_EQ("koan", contents);
  EXPECT_TRUE(base::PathExists(to.AppendASCII(idb)));
  EXPECT_FALSE(base::PathExists(to.AppendASCII("Managed Extension Settings")));
  // No half copies left.
  for (const base::FilePath& file : FilesIn(to)) {
    EXPECT_EQ(std::string::npos, file.value().find("koan-import")) << file;
  }
  // Bitwarden had none in the source: none made.
  EXPECT_FALSE(base::PathExists(
      to.AppendASCII(base::StrCat({"Local Extension Settings/", kBitwarden}))));
  // Not an extension id: nothing.
  const std::vector<std::string> bad = {"../x"};
  CopyExtensionStorage(from, temp.GetPath().AppendASCII("other"), bad);
  EXPECT_FALSE(base::PathExists(temp.GetPath().AppendASCII("other")));
}

}  // namespace

}  // namespace koan::importer
