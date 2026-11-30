// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_chromium_profile_reader.h"

#include <algorithm>
#include <array>
#include <utility>

#include "base/check.h"
#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/json/json_reader.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/string_view_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "crypto/aes_cbc.h"
#include "koan/browser/importer/koan_imported_spaces.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "third_party/boringssl/src/include/openssl/evp.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace koan::importer {

namespace {

using user_data_importer::ImportedBookmarkEntry;
using user_data_importer::ImportedPasswordForm;
using user_data_importer::ImporterURLRow;

// The tag of the importers' reads of other browsers' files (sql/
// histograms.xml has no other importer tag; Koan reports no metrics).
inline constexpr sql::Database::Tag kDatabaseTag{"FirefoxImporter"};

// os_crypt's parameters: on macOS (keychain_key_provider.mm,
// os_crypt_mac.mm) and on Linux (posix_key_provider.cc,
// freedesktop_secret_key_provider.cc).
constexpr std::string_view kSalt = "saltysalt";
constexpr uint32_t kMacIterations = 1003;
constexpr uint32_t kLinuxIterations = 1;
constexpr std::string_view kMacPrefix = "v10";
constexpr std::string_view kLinuxBasicPrefix = "v10";
constexpr std::string_view kLinuxKeyringPrefix = "v11";
// Linux's fixed secret for passwords saved without a keyring.
constexpr std::string_view kLinuxBasicSecret = "peanuts";

// Bookmark folders deeper than this are cut (a hostile file).
constexpr int kMaxDepth = 32;

// The pages worth importing (as Zen's Arc import).
bool IsImportableUrl(const GURL& url) {
  return url.is_valid() &&
         (url.SchemeIsHTTPOrHTTPS() || url.SchemeIs(url::kFtpScheme) ||
          url.SchemeIsFile());
}

}  // namespace

bool OpenCopy(const base::FilePath& file,
              base::ScopedTempDir& temp_dir,
              sql::Database& db) {
  if (!base::PathExists(file) || !temp_dir.CreateUniqueTempDir()) {
    return false;
  }
  const base::FilePath copy = temp_dir.GetPath().Append(file.BaseName());
  if (!base::CopyFile(file, copy)) {
    return false;
  }
  for (const char* suffix : {"-journal", "-wal"}) {
    const base::FilePath side(file.value() + suffix);
    if (base::PathExists(side)) {
      base::CopyFile(side, base::FilePath(copy.value() + suffix));
    }
  }
  return db.Open(copy);
}

namespace {

// Chromium's Bookmarks JSON: a node and, for a folder, its children.
void AddBookmarkNode(const base::DictValue& node,
                     bool in_toolbar,
                     std::vector<std::u16string>& path,
                     int depth,
                     std::vector<ImportedBookmarkEntry>& entries) {
  const std::string* type = node.FindString("type");
  const std::string* name = node.FindString("name");
  if (!type || depth > kMaxDepth) {
    return;
  }
  ImportedBookmarkEntry entry;
  entry.in_toolbar = in_toolbar;
  entry.path = path;
  entry.title = name ? base::UTF8ToUTF16(*name) : std::u16string();
  int64_t added = 0;
  const std::string* date_added = node.FindString("date_added");
  entry.creation_time = date_added && base::StringToInt64(*date_added, &added)
                            ? FromChromiumTime(added)
                            : base::Time::Now();
  if (*type == "url") {
    const std::string* url = node.FindString("url");
    entry.url = url ? GURL(*url) : GURL();
    if (entry.url.is_valid()) {
      entries.push_back(std::move(entry));
    }
    return;
  }
  if (*type != "folder") {
    return;
  }
  const base::ListValue* children = node.FindList("children");
  if (!children || children->empty()) {
    entry.is_folder = true;
    entries.push_back(std::move(entry));
    return;
  }
  path.push_back(entry.title);
  for (const base::Value& child : *children) {
    if (child.is_dict()) {
      AddBookmarkNode(child.GetDict(), in_toolbar, path, depth + 1, entries);
    }
  }
  path.pop_back();
}

// Arc's pinned tabs and folders (koan_imported_spaces.h) as bookmarks in
// `path`, a folder for each of Arc's.
void AddArcItems(const std::vector<ImportedItem>& items,
                 std::vector<std::u16string>& path,
                 std::vector<ImportedBookmarkEntry>& entries) {
  for (const ImportedItem& item : items) {
    if (item.is_folder) {
      path.push_back(item.title.empty() ? u"Folder" : item.title);
      AddArcItems(item.children, path, entries);
      path.pop_back();
      continue;
    }
    ImportedBookmarkEntry entry;
    entry.url = item.url;
    entry.path = path;
    entry.title = item.title;
    entry.creation_time = base::Time::Now();
    entries.push_back(std::move(entry));
  }
}

SafeStorageKey DeriveKey(std::string_view secret, uint32_t iterations) {
  SafeStorageKey key;
  const base::span<const uint8_t> salt = base::as_byte_span(kSalt);
  CHECK(PKCS5_PBKDF2_HMAC_SHA1(secret.data(), secret.size(), salt.data(),
                               salt.size(), iterations, key.size(),
                               key.data()));
  return key;
}

}  // namespace

SafeStorageKey DeriveSafeStorageKey(std::string_view keychain_secret) {
  return DeriveKey(keychain_secret, kMacIterations);
}

SafeStorageKey DeriveLinuxSafeStorageKey(std::string_view secret) {
  return DeriveKey(secret, kLinuxIterations);
}

std::vector<PasswordKey> MacPasswordKeys(std::string_view keychain_secret) {
  return {{kMacPrefix, DeriveSafeStorageKey(keychain_secret)}};
}

std::vector<PasswordKey> LinuxPasswordKeys(
    const std::optional<std::string>& keyring_secret) {
  std::vector<PasswordKey> keys = {
      {kLinuxBasicPrefix, DeriveLinuxSafeStorageKey(kLinuxBasicSecret)}};
  if (keyring_secret) {
    keys.push_back(
        {kLinuxKeyringPrefix, DeriveLinuxSafeStorageKey(*keyring_secret)});
  }
  return keys;
}

std::optional<std::vector<uint8_t>> DecryptSafeStorage(
    base::span<const uint8_t> encrypted,
    base::span<const PasswordKey> keys) {
  const auto it = std::ranges::find_if(keys, [&](const PasswordKey& key) {
    return base::as_string_view(encrypted).starts_with(key.prefix);
  });
  if (it == keys.end()) {
    return std::nullopt;
  }
  static constexpr std::array<uint8_t, crypto::aes_cbc::kBlockSize> kIv = {
      ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ',
      ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' '};
  return crypto::aes_cbc::Decrypt(it->key, kIv,
                                  encrypted.subspan(it->prefix.size()));
}

std::optional<std::u16string> DecryptPassword(
    base::span<const uint8_t> encrypted,
    base::span<const PasswordKey> keys) {
  const std::optional<std::vector<uint8_t>> plain =
      DecryptSafeStorage(encrypted, keys);
  if (!plain || !base::IsStringUTF8(base::as_string_view(*plain))) {
    return std::nullopt;
  }
  return base::UTF8ToUTF16(base::as_string_view(*plain));
}

base::Time FromChromiumTime(int64_t microseconds) {
  return base::Time::FromDeltaSinceWindowsEpoch(
      base::Microseconds(microseconds));
}

std::vector<ImportedBookmarkEntry> ParseBookmarksJson(std::string_view json) {
  std::vector<ImportedBookmarkEntry> entries;
  std::optional<base::DictValue> file =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  const base::DictValue* roots = file ? file->FindDict("roots") : nullptr;
  if (!roots) {
    return entries;
  }
  static constexpr struct {
    const char* key;
    const char16_t* fallback_name;
    bool in_toolbar;
  } kRoots[] = {
      {"bookmark_bar", u"Bookmarks bar", true},
      {"other", u"Other bookmarks", false},
      {"synced", u"Mobile bookmarks", false},
  };
  for (const auto& root : kRoots) {
    const base::DictValue* node = roots->FindDict(root.key);
    const base::ListValue* children =
        node ? node->FindList("children") : nullptr;
    if (!children) {
      continue;
    }
    const std::string* name = node->FindString("name");
    std::vector<std::u16string> path = {
        name && !name->empty() ? base::UTF8ToUTF16(*name)
                               : std::u16string(root.fallback_name)};
    for (const base::Value& child : *children) {
      if (child.is_dict()) {
        AddBookmarkNode(child.GetDict(), root.in_toolbar, path, 1, entries);
      }
    }
  }
  return entries;
}

std::vector<ImportedBookmarkEntry> ParseArcSidebar(
    std::string_view json,
    std::string_view profile_dir_name) {
  const ImportedSpaces plan = ParseArcSpaces(json, profile_dir_name);
  std::vector<ImportedBookmarkEntry> entries;
  std::vector<std::u16string> path = {u"Favorites"};
  AddArcItems(plan.essentials, path, entries);
  for (const ImportedSpace& space : plan.spaces) {
    path = {space.name};
    AddArcItems(space.items, path, entries);
  }
  return entries;
}

std::vector<ImporterURLRow> ReadHistory(const base::FilePath& history_file) {
  std::vector<ImporterURLRow> rows;
  base::ScopedTempDir temp_dir;
  sql::Database db(kDatabaseTag);
  static constexpr char kQuery[] =
      "SELECT url, title, visit_count, typed_count, last_visit_time, hidden "
      "FROM urls";
  if (!OpenCopy(history_file, temp_dir, db) || !db.IsSQLValid(kQuery)) {
    return rows;
  }
  sql::Statement s(db.GetUniqueStatement(kQuery));
  while (s.Step()) {
    GURL url(s.ColumnStringView(0));
    if (!IsImportableUrl(url)) {
      continue;
    }
    ImporterURLRow row(url);
    row.title = s.ColumnString16(1);
    row.visit_count = s.ColumnInt(2);
    row.typed_count = s.ColumnInt(3);
    row.last_visit = s.ColumnTime(4);
    row.hidden = s.ColumnBool(5);
    rows.push_back(std::move(row));
  }
  return rows;
}

std::map<GURL, std::u16string> ReadHistoryTitles(
    const base::FilePath& history_file,
    const std::set<GURL>& urls) {
  std::map<GURL, std::u16string> titles;
  base::ScopedTempDir temp_dir;
  sql::Database db(kDatabaseTag);
  static constexpr char kQuery[] = "SELECT title FROM urls WHERE url = ?";
  if (urls.empty() || !OpenCopy(history_file, temp_dir, db) ||
      !db.IsSQLValid(kQuery)) {
    return titles;
  }
  sql::Statement s(db.GetUniqueStatement(kQuery));
  for (const GURL& url : urls) {
    s.Reset(/*clear_bound_vars=*/true);
    s.BindString(0, url.spec());
    if (s.Step()) {
      std::u16string title = s.ColumnString16(0);
      if (!title.empty()) {
        titles.emplace(url, std::move(title));
      }
    }
  }
  return titles;
}

std::vector<ImportedPasswordForm> ReadLogins(
    const base::FilePath& login_data_file,
    base::span<const PasswordKey> keys) {
  std::vector<ImportedPasswordForm> forms;
  base::ScopedTempDir temp_dir;
  sql::Database db(kDatabaseTag);
  static constexpr char kQuery[] =
      "SELECT origin_url, action_url, username_element, username_value, "
      "password_element, password_value, signon_realm, blacklisted_by_user, "
      "scheme FROM logins";
  if (!OpenCopy(login_data_file, temp_dir, db) || !db.IsSQLValid(kQuery)) {
    return forms;
  }
  sql::Statement s(db.GetUniqueStatement(kQuery));
  while (s.Step()) {
    ImportedPasswordForm form;
    // Chromium's PasswordForm::Scheme: 0 HTML, 1 Basic (2 Digest, 3 Other,
    // 4 Username only have no importer form).
    switch (s.ColumnInt(8)) {
      case 0:
        form.scheme = ImportedPasswordForm::Scheme::kHtml;
        break;
      case 1:
        form.scheme = ImportedPasswordForm::Scheme::kBasic;
        break;
      default:
        continue;
    }
    form.url = GURL(s.ColumnStringView(0));
    form.action = GURL(s.ColumnStringView(1));
    form.username_element = s.ColumnString16(2);
    form.username_value = s.ColumnString16(3);
    form.password_element = s.ColumnString16(4);
    form.signon_realm = s.ColumnString(6);
    form.blocked_by_user = s.ColumnBool(7);
    if (!form.url.is_valid() || form.signon_realm.empty()) {
      continue;
    }
    if (!form.blocked_by_user) {
      // A federated sign-in has no password: nothing to import.
      std::optional<std::u16string> password =
          DecryptPassword(s.ColumnBlob(5), keys);
      if (!password || password->empty()) {
        continue;
      }
      form.password_value = std::move(*password);
    }
    forms.push_back(std::move(form));
  }
  return forms;
}

std::vector<user_data_importer::SearchEngineInfo> ReadSearchEngines(
    const base::FilePath& web_data_file) {
  std::vector<user_data_importer::SearchEngineInfo> engines;
  base::ScopedTempDir temp_dir;
  sql::Database db(kDatabaseTag);
  // A user's own: no prepopulate_id, not safe_for_autoreplace (the ones the
  // browser made from sites' search forms are), not a policy's.
  static constexpr char kQuery[] =
      "SELECT short_name, keyword, url FROM keywords "
      "WHERE prepopulate_id = 0 AND safe_for_autoreplace = 0 "
      "AND created_by_policy = 0";
  if (!OpenCopy(web_data_file, temp_dir, db) || !db.IsSQLValid(kQuery)) {
    return engines;
  }
  sql::Statement s(db.GetUniqueStatement(kQuery));
  while (s.Step()) {
    user_data_importer::SearchEngineInfo engine;
    engine.display_name = s.ColumnString16(0);
    engine.keyword = s.ColumnString16(1);
    engine.url = s.ColumnString16(2);
    // A page's address with the search terms ({searchTerms}, kept as is):
    // http(s) only, never a browser page or script.
    const GURL url(engine.url);
    if (engine.keyword.empty() || !url.is_valid() ||
        !url.SchemeIsHTTPOrHTTPS()) {
      continue;
    }
    engines.push_back(std::move(engine));
  }
  return engines;
}

std::vector<FormEntry> ReadFormEntries(const base::FilePath& web_data_file) {
  std::vector<FormEntry> entries;
  base::ScopedTempDir temp_dir;
  sql::Database db(kDatabaseTag);
  // Its dates are seconds since 1970 (autocomplete_table.cc).
  static constexpr char kQuery[] =
      "SELECT name, value, count, date_created, date_last_used FROM autofill";
  if (!OpenCopy(web_data_file, temp_dir, db) || !db.IsSQLValid(kQuery)) {
    return entries;
  }
  sql::Statement s(db.GetUniqueStatement(kQuery));
  while (s.Step()) {
    FormEntry entry;
    entry.name = s.ColumnString16(0);
    entry.value = s.ColumnString16(1);
    if (entry.name.empty() || entry.value.empty()) {
      continue;
    }
    entry.times_used = s.ColumnInt(2);
    entry.first_used = base::Time::FromTimeT(s.ColumnInt64(3));
    entry.last_used = base::Time::FromTimeT(s.ColumnInt64(4));
    entries.push_back(std::move(entry));
  }
  return entries;
}

bool OpenDatabaseCopy(const base::FilePath& file,
                      base::ScopedTempDir& temp_dir,
                      sql::Database& db) {
  return OpenCopy(file, temp_dir, db);
}

}  // namespace koan::importer
