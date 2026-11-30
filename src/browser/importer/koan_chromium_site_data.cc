// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_chromium_site_data.h"

#include <array>
#include <memory>
#include <utility>

#include "base/containers/span.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/json/json_reader.h"
#include "base/strings/cstring_view.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/string_view_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "base/version.h"
#include "build/build_config.h"
#include "crypto/hash.h"
#include "net/cookies/cookie_constants.h"
#include "net/cookies/cookie_partition_key.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "url/gurl.h"
#include "url/url_constants.h"

#if BUILDFLAG(IS_POSIX)
#include <sys/stat.h>
#endif

namespace koan::importer {

namespace {

// The importers' tag (koan_chromium_profile_reader.cc).
inline constexpr sql::Database::Tag kDatabaseTag{"FirefoxImporter"};

// From this database version on, an encrypted value starts with the SHA-256
// of its host key (sqlite_persistent_cookie_store.cc).
constexpr int kHashedValueVersion = 24;

// The columns of the cookies table, by the version that added them, with
// what an older table's cookies have instead.
struct Column {
  base::cstring_view name;
  // Null for a column every version 18 table has.
  const char* fallback;
};
constexpr auto kColumns = std::to_array<Column>({
    {"creation_utc", nullptr},
    {"host_key", nullptr},
    {"top_frame_site_key", "''"},
    {"name", nullptr},
    {"value", nullptr},
    {"encrypted_value", nullptr},
    {"path", nullptr},
    {"expires_utc", nullptr},
    {"is_secure", nullptr},
    {"is_httponly", nullptr},
    {"last_access_utc", nullptr},
    {"priority", "1"},
    {"samesite", "-1"},
    {"source_scheme", "0"},
    {"source_port", "-1"},
    {"last_update_utc", "0"},
    {"source_type", "0"},
    {"has_cross_site_ancestor", "0"},
});
enum ColumnIndex {
  kCreation,
  kHostKey,
  kTopFrameSiteKey,
  kName,
  kValue,
  kEncryptedValue,
  kPath,
  kExpires,
  kSecure,
  kHttpOnly,
  kLastAccess,
  kPriority,
  kSameSite,
  kSourceScheme,
  kSourcePort,
  kLastUpdate,
  kSourceType,
  kHasCrossSiteAncestor,
};

// The database's enums (sqlite_persistent_cookie_store.cc's DBCookie*).
net::CookiePriority PriorityOf(int value) {
  switch (value) {
    case 0:
      return net::COOKIE_PRIORITY_LOW;
    case 2:
      return net::COOKIE_PRIORITY_HIGH;
    default:
      return net::COOKIE_PRIORITY_MEDIUM;
  }
}

net::CookieSameSite SameSiteOf(int value) {
  switch (value) {
    case 0:
      return net::CookieSameSite::NO_RESTRICTION;
    case 1:
      return net::CookieSameSite::LAX_MODE;
    case 2:
      return net::CookieSameSite::STRICT_MODE;
    default:
      // Unspecified, and the deprecated Extended (3).
      return net::CookieSameSite::UNSPECIFIED;
  }
}

net::CookieSourceScheme SourceSchemeOf(int value) {
  switch (value) {
    case 1:
      return net::CookieSourceScheme::kNonSecure;
    case 2:
      return net::CookieSourceScheme::kSecure;
    default:
      return net::CookieSourceScheme::kUnset;
  }
}

net::CookieSourceType SourceTypeOf(int value) {
  switch (value) {
    case 1:
      return net::CookieSourceType::kHTTP;
    case 2:
      return net::CookieSourceType::kScript;
    default:
      // Other, and the old Unknown (0), as Chromium reads it.
      return net::CookieSourceType::kOther;
  }
}

// The cookie database's version (its meta table), or 0.
int DatabaseVersion(sql::Database& db) {
  static constexpr char kQuery[] =
      "SELECT value FROM meta WHERE key = 'version'";
  if (!db.IsSQLValid(kQuery)) {
    return 0;
  }
  sql::Statement s(db.GetUniqueStatement(kQuery));
  int version = 0;
  return s.Step() && base::StringToInt(s.ColumnStringView(0), &version)
             ? version
             : 0;
}

// The major version of a version string ("120.0.6099.109"), or nullopt.
std::optional<int> MajorOf(std::string_view text) {
  const base::Version version(base::TrimWhitespaceASCII(text, base::TRIM_ALL));
  if (!version.IsValid() || version.components().empty()) {
    return std::nullopt;
  }
  return static_cast<int>(version.components()[0]);
}

bool IsRegularFile(const base::FileEnumerator::FileInfo& info) {
#if BUILDFLAG(IS_POSIX)
  return S_ISREG(info.stat().st_mode);
#else
  return !info.IsDirectory();
#endif
}

// Copies the folder `from` into `to` (made), folders and regular files only.
bool CopyFolder(const base::FilePath& from, const base::FilePath& to) {
  if (!base::CreateDirectory(to)) {
    return false;
  }
  bool ok = true;
  // SHOW_SYM_LINKS: a link is listed as itself (and skipped below), never
  // followed into.
  base::FileEnumerator files(from, /*recursive=*/true,
                             base::FileEnumerator::FILES |
                                 base::FileEnumerator::DIRECTORIES |
                                 base::FileEnumerator::SHOW_SYM_LINKS);
  for (base::FilePath path = files.Next(); !path.empty(); path = files.Next()) {
    base::FilePath target = to;
    if (!from.AppendRelativePath(path, &target) || base::IsLink(path)) {
      continue;
    }
    const base::FileEnumerator::FileInfo info = files.GetInfo();
    if (info.IsDirectory()) {
      ok &= base::CreateDirectory(target);
    } else if (IsRegularFile(info)) {
      ok &= base::CreateDirectory(target.DirName()) &&
            base::CopyFile(path, target);
    }
  }
  return ok;
}

}  // namespace

base::FilePath CookiesFileOf(const base::FilePath& profile_dir) {
  const base::FilePath network =
      profile_dir.AppendASCII("Network").AppendASCII("Cookies");
  return base::PathExists(network) ? network
                                   : profile_dir.AppendASCII("Cookies");
}

std::vector<net::CanonicalCookie> ReadCookies(
    const base::FilePath& cookies_file,
    base::span<const PasswordKey> keys,
    base::Time now) {
  std::vector<net::CanonicalCookie> cookies;
  base::ScopedTempDir temp_dir;
  sql::Database db(kDatabaseTag);
  if (!OpenDatabaseCopy(cookies_file, temp_dir, db) ||
      !db.DoesTableExist("cookies")) {
    return cookies;
  }
  const bool hashed = DatabaseVersion(db) >= kHashedValueVersion;
  std::string query = "SELECT ";
  for (const Column& column : kColumns) {
    const bool missing =
        column.fallback && !db.DoesColumnExist("cookies", column.name);
    base::StrAppend(&query, {&column == &kColumns.front() ? "" : ", ",
                             missing ? std::string_view(column.fallback)
                                     : std::string_view(column.name)});
  }
  query += " FROM cookies";
  if (!db.IsSQLValid(query)) {
    return cookies;
  }
  sql::Statement s(db.GetUniqueStatement(query));
  while (s.Step()) {
    const std::string host_key = s.ColumnString(kHostKey);
    std::string value = s.ColumnString(kValue);
    const base::span<const uint8_t> encrypted = s.ColumnBlob(kEncryptedValue);
    if (!encrypted.empty()) {
      std::optional<std::vector<uint8_t>> plain =
          DecryptSafeStorage(encrypted, keys);
      if (!plain) {
        continue;
      }
      std::string_view decrypted = base::as_string_view(*plain);
      if (hashed) {
        const auto hash = crypto::hash::Sha256(host_key);
        if (!decrypted.starts_with(base::as_string_view(hash))) {
          continue;
        }
        decrypted.remove_prefix(hash.size());
      }
      value = std::string(decrypted);
    }
    base::expected<std::optional<net::CookiePartitionKey>, std::string>
        partition_key = net::CookiePartitionKey::FromStorage(
            s.ColumnString(kTopFrameSiteKey),
            s.ColumnBool(kHasCrossSiteAncestor));
    if (!partition_key.has_value()) {
      continue;
    }
    std::unique_ptr<net::CanonicalCookie> cookie =
        net::CanonicalCookie::FromStorage(
            s.ColumnString(kName), std::move(value), host_key,
            s.ColumnString(kPath), s.ColumnTime(kCreation),
            s.ColumnTime(kExpires), s.ColumnTime(kLastAccess),
            s.ColumnTime(kLastUpdate), s.ColumnBool(kSecure),
            s.ColumnBool(kHttpOnly), SameSiteOf(s.ColumnInt(kSameSite)),
            PriorityOf(s.ColumnInt(kPriority)),
            std::move(partition_key).value(),
            SourceSchemeOf(s.ColumnInt(kSourceScheme)),
            s.ColumnInt(kSourcePort), SourceTypeOf(s.ColumnInt(kSourceType)),
            net::CanonicalCookieFromStorageCallSite::
                kSqlitePersistentCookieStore);
    if (cookie && !cookie->IsExpired(now)) {
      cookies.push_back(std::move(*cookie));
    }
  }
  return cookies;
}

GURL CookieSourceUrl(const net::CanonicalCookie& cookie) {
  const bool secure = cookie.SecureAttribute() ||
                      cookie.SourceScheme() == net::CookieSourceScheme::kSecure;
  const int port = cookie.SourcePort();
  const int default_port = secure ? 443 : 80;
  const bool has_port = port > 0 && port <= 65535 && port != default_port;
  return GURL(
      base::StrCat({secure ? url::kHttpsScheme : url::kHttpScheme,
                    url::kStandardSchemeSeparator, cookie.DomainWithoutDot(),
                    has_port ? ":" + base::NumberToString(port) : std::string(),
                    cookie.Path().empty() ? "/" : cookie.Path()}));
}

std::optional<int> SourceChromiumMajorVersion(
    const base::FilePath& user_data_dir,
    const base::FilePath& profile_dir) {
  // Both are small: a version, and Preferences (a few MB at most).
  constexpr size_t kMaxLastVersionBytes = 64;
  constexpr size_t kMaxPreferencesBytes = 32 * 1024 * 1024;
  std::string text;
  if (base::ReadFileToStringWithMaxSize(
          user_data_dir.AppendASCII("Last Version"), &text,
          kMaxLastVersionBytes)) {
    if (std::optional<int> major = MajorOf(text)) {
      return major;
    }
  }
  if (!base::ReadFileToStringWithMaxSize(profile_dir.AppendASCII("Preferences"),
                                         &text, kMaxPreferencesBytes)) {
    return std::nullopt;
  }
  const std::optional<base::DictValue> preferences =
      base::JSONReader::ReadDict(text, base::JSON_PARSE_RFC);
  const std::string* version = preferences
                                   ? preferences->FindStringByDottedPath(
                                         "extensions.last_chrome_version")
                                   : nullptr;
  return version ? MajorOf(*version) : std::nullopt;
}

std::vector<std::string> StorageFoldersToCopy(
    std::optional<int> source_major_version,
    int koan_major_version) {
  std::vector<std::string> folders = {"Local Storage", "File System"};
  if (source_major_version && *source_major_version <= koan_major_version) {
    folders.insert(folders.end(),
                   {"IndexedDB", "Service Worker", "WebStorage"});
  }
  return folders;
}

bool CopyStorageFolders(const base::FilePath& from,
                        const base::FilePath& to,
                        base::span<const std::string> folders) {
  bool ok = true;
  for (const std::string& folder : folders) {
    const base::FilePath source = from.AppendASCII(folder);
    if (base::IsLink(source) || !base::DirectoryExists(source)) {
      continue;
    }
    ok &= CopyFolder(source, to.AppendASCII(folder));
  }
  return ok;
}

std::u16string KoanProfileName(std::string_view dir, std::u16string_view name) {
  std::u16string trimmed(base::TrimWhitespace(name, base::TRIM_ALL));
  return trimmed.empty() ? base::UTF8ToUTF16(dir) : trimmed;
}

}  // namespace koan::importer
