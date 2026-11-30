// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_chromium_site_data.h"

#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/strings/string_number_conversions.h"
#include "base/time/time.h"
#include "build/build_config.h"
#include "koan/browser/importer/koan_imported_spaces.h"
#include "net/base/schemeful_site.h"
#include "net/cookies/cookie_constants.h"
#include "net/cookies/cookie_partition_key.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

#if BUILDFLAG(IS_POSIX)
#include <sys/stat.h>
#endif

namespace koan::importer {

namespace {

// Linux's "v10" key (PBKDF2-HMAC-SHA1 of "peanuts", 1 round), and under it
// (AES-128-CBC, 16-space IV), computed with Python's hashlib and `openssl
// enc` so that the format is checked against other code than Chromium's:
// SHA-256(".example.com") + "fixture-session" (a version 24 value), and
// "fixture-old" alone (before version 24). Fixture values, not a real
// cookie's.
constexpr char kHashedValueHex[] =
    "1bb654833fa6f8a731528db92d657dc37c87544a81ba7875d0681273543b4e4fb9795afef"
    "9624611c86a3497fd4a5eb0";
constexpr char kOldValueHex[] = "c8d1d2d50c78c25a1ebfd94ecdcb36ae";

std::vector<PasswordKey> Keys() {
  return {{"v10", DeriveLinuxSafeStorageKey("peanuts")}};
}

std::vector<uint8_t> V10(std::string_view hex) {
  std::vector<uint8_t> bytes = {'v', '1', '0'};
  std::vector<uint8_t> body;
  EXPECT_TRUE(base::HexStringToBytes(hex, &body));
  bytes.insert(bytes.end(), body.begin(), body.end());
  return bytes;
}

int64_t Chromium(base::Time time) {
  return time.ToDeltaSinceWindowsEpoch().InMicroseconds();
}

// A cookie database of `version` with the table Chromium's version 24 has
// (sqlite_persistent_cookie_store.cc's CreateV24Schema()).
void CreateV24(sql::Database& db, int version) {
  ASSERT_TRUE(db.Execute(
      "CREATE TABLE meta(key LONGVARCHAR NOT NULL UNIQUE PRIMARY KEY, value "
      "LONGVARCHAR)"));
  sql::Statement meta(db.GetUniqueStatement(
      "INSERT INTO meta VALUES ('version', ?), ('last_compatible_version', "
      "?)"));
  meta.BindString(0, base::NumberToString(version));
  meta.BindString(1, base::NumberToString(version));
  ASSERT_TRUE(meta.Run());
  ASSERT_TRUE(db.Execute(
      "CREATE TABLE cookies(creation_utc INTEGER NOT NULL, host_key TEXT NOT "
      "NULL, top_frame_site_key TEXT NOT NULL, name TEXT NOT NULL, value TEXT "
      "NOT NULL, encrypted_value BLOB NOT NULL, path TEXT NOT NULL, "
      "expires_utc INTEGER NOT NULL, is_secure INTEGER NOT NULL, is_httponly "
      "INTEGER NOT NULL, last_access_utc INTEGER NOT NULL, has_expires "
      "INTEGER NOT NULL, is_persistent INTEGER NOT NULL, priority INTEGER NOT "
      "NULL, samesite INTEGER NOT NULL, source_scheme INTEGER NOT NULL, "
      "source_port INTEGER NOT NULL, last_update_utc INTEGER NOT NULL, "
      "source_type INTEGER NOT NULL, has_cross_site_ancestor INTEGER NOT "
      "NULL)"));
}

struct Row {
  const char* host = "";
  const char* top_frame_site = "";
  const char* name = "";
  const char* value = "";
  std::vector<uint8_t> encrypted;
  const char* path = "/";
  base::Time expires;
  bool secure = false;
  bool httponly = false;
  int priority = 1;
  int samesite = -1;
  int source_scheme = 0;
  int source_port = -1;
  int source_type = 0;
  bool cross_site_ancestor = false;
};

void Insert(sql::Database& db,
            const Row& row,
            base::Time creation,
            base::Time last_access,
            base::Time last_update) {
  sql::Statement s(db.GetUniqueStatement(
      "INSERT INTO cookies VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, "
      "?, ?, ?, ?, ?, ?)"));
  s.BindInt64(0, Chromium(creation));
  s.BindString(1, row.host);
  s.BindString(2, row.top_frame_site);
  s.BindString(3, row.name);
  s.BindString(4, row.value);
  s.BindBlob(5, row.encrypted);
  s.BindString(6, row.path);
  s.BindInt64(7, row.expires.is_null() ? 0 : Chromium(row.expires));
  s.BindBool(8, row.secure);
  s.BindBool(9, row.httponly);
  s.BindInt64(10, Chromium(last_access));
  s.BindBool(11, !row.expires.is_null());
  s.BindBool(12, !row.expires.is_null());
  s.BindInt(13, row.priority);
  s.BindInt(14, row.samesite);
  s.BindInt(15, row.source_scheme);
  s.BindInt(16, row.source_port);
  s.BindInt64(17, Chromium(last_update));
  s.BindInt(18, row.source_type);
  s.BindBool(19, row.cross_site_ancestor);
  ASSERT_TRUE(s.Run());
}

const net::CanonicalCookie* Named(
    const std::vector<net::CanonicalCookie>& cookies,
    std::string_view name) {
  for (const net::CanonicalCookie& cookie : cookies) {
    if (cookie.Name() == name) {
      return &cookie;
    }
  }
  return nullptr;
}

}  // namespace

// A version 24 database: the value decrypted with the "v10" key, its host
// key's hash checked and taken off, and every field mapped.
TEST(KoanChromiumSiteDataTest, ReadsVersion24Cookies) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath file = dir.GetPath().AppendASCII("Cookies");
  const base::Time now = base::Time::Now();
  const base::Time creation = now - base::Days(10);
  const base::Time last_access = now - base::Days(2);
  const base::Time last_update = now - base::Days(3);
  const base::Time expires = now + base::Days(30);
  {
    sql::Database db(sql::Database::Tag("Test"));
    ASSERT_TRUE(db.Open(file));
    CreateV24(db, 24);
    // Every field set to something other than its default.
    Insert(db,
           {.host = ".example.com",
            .name = "session",
            .encrypted = V10(kHashedValueHex),
            .path = "/app",
            .expires = expires,
            .secure = true,
            .httponly = true,
            .priority = 2,
            .samesite = 2,
            .source_scheme = 2,
            .source_port = 8443,
            .source_type = 1},
           creation, last_access, last_update);
    // A partitioned cookie (CHIPS): its partition key comes along.
    Insert(db,
           {.host = "embed.example",
            .top_frame_site = "https://top.example",
            .name = "__Host-partitioned",
            .value = "plain",
            .secure = true,
            .samesite = 0,
            .source_scheme = 2,
            .source_port = 443,
            .source_type = 2,
            .cross_site_ancestor = true},
           creation, last_access, last_update);
    // A session cookie, plain (saved without encryption).
    Insert(db, {.host = "plain.example", .name = "plain", .value = "p"},
           creation, last_access, last_update);
    // Left out: expired; another host's hash; another key; not canonical.
    Insert(db,
           {.host = ".example.com",
            .name = "expired",
            .encrypted = V10(kHashedValueHex),
            .expires = now - base::Days(1)},
           creation, last_access, last_update);
    Insert(db,
           {.host = ".other.example",
            .name = "wrong-host",
            .encrypted = V10(kHashedValueHex)},
           creation, last_access, last_update);
    std::vector<uint8_t> v11 = V10(kHashedValueHex);
    v11[2] = '1';
    Insert(db, {.host = ".example.com", .name = "v11", .encrypted = v11},
           creation, last_access, last_update);
    Insert(db, {.host = "bad host!", .name = "bad", .value = "x"}, creation,
           last_access, last_update);
  }

  const std::vector<net::CanonicalCookie> cookies =
      ReadCookies(file, Keys(), now);
  ASSERT_EQ(3u, cookies.size());

  const net::CanonicalCookie* session = Named(cookies, "session");
  ASSERT_TRUE(session);
  EXPECT_EQ("fixture-session", session->Value());
  EXPECT_EQ(".example.com", session->Domain());
  EXPECT_EQ("/app", session->Path());
  EXPECT_EQ(creation, session->CreationDate());
  EXPECT_EQ(expires, session->ExpiryDate());
  EXPECT_EQ(last_access, session->LastAccessDate());
  EXPECT_EQ(last_update, session->LastUpdateDate());
  EXPECT_TRUE(session->SecureAttribute());
  EXPECT_TRUE(session->IsHttpOnly());
  EXPECT_TRUE(session->IsPersistent());
  EXPECT_EQ(net::COOKIE_PRIORITY_HIGH, session->Priority());
  EXPECT_EQ(net::CookieSameSite::STRICT_MODE, session->SameSite());
  EXPECT_EQ(net::CookieSourceScheme::kSecure, session->SourceScheme());
  EXPECT_EQ(8443, session->SourcePort());
  EXPECT_EQ(net::CookieSourceType::kHTTP, session->SourceType());
  EXPECT_FALSE(session->IsPartitioned());
  EXPECT_EQ(GURL("https://example.com:8443/app"), CookieSourceUrl(*session));

  const net::CanonicalCookie* partitioned =
      Named(cookies, "__Host-partitioned");
  ASSERT_TRUE(partitioned);
  ASSERT_TRUE(partitioned->IsPartitioned());
  EXPECT_EQ(net::SchemefulSite(GURL("https://top.example")),
            partitioned->PartitionKey()->site());
  EXPECT_TRUE(partitioned->PartitionKey()->IsThirdParty());
  EXPECT_EQ(net::CookieSameSite::NO_RESTRICTION, partitioned->SameSite());
  EXPECT_EQ(net::CookieSourceType::kScript, partitioned->SourceType());
  EXPECT_EQ(GURL("https://embed.example/"), CookieSourceUrl(*partitioned));

  const net::CanonicalCookie* plain = Named(cookies, "plain");
  ASSERT_TRUE(plain);
  EXPECT_EQ("p", plain->Value());
  EXPECT_FALSE(plain->IsPersistent());
  EXPECT_EQ(net::COOKIE_PRIORITY_MEDIUM, plain->Priority());
  EXPECT_EQ(net::CookieSameSite::UNSPECIFIED, plain->SameSite());
  EXPECT_EQ(net::CookieSourceScheme::kUnset, plain->SourceScheme());
  EXPECT_EQ(GURL("http://plain.example/"), CookieSourceUrl(*plain));

  // Without the key, only the plain ones.
  EXPECT_EQ(2u, ReadCookies(file, {}, now).size());
  // No database: none.
  EXPECT_TRUE(
      ReadCookies(dir.GetPath().AppendASCII("missing"), Keys(), now).empty());
}

// Before version 24 the value has no hash; an older table's missing columns
// (version 18 had no source type nor cross-site ancestor bit) take their
// defaults.
TEST(KoanChromiumSiteDataTest, ReadsOlderCookies) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::Time now = base::Time::Now();
  const base::FilePath v23 = dir.GetPath().AppendASCII("Cookies23");
  {
    sql::Database db(sql::Database::Tag("Test"));
    ASSERT_TRUE(db.Open(v23));
    CreateV24(db, 23);
    Insert(db,
           {.host = "old.example",
            .name = "old",
            .encrypted = V10(kOldValueHex),
            .expires = now + base::Days(1)},
           now, now, now);
  }
  std::vector<net::CanonicalCookie> cookies = ReadCookies(v23, Keys(), now);
  ASSERT_EQ(1u, cookies.size());
  EXPECT_EQ("fixture-old", cookies[0].Value());

  const base::FilePath v18 = dir.GetPath().AppendASCII("Cookies18");
  {
    sql::Database db(sql::Database::Tag("Test"));
    ASSERT_TRUE(db.Open(v18));
    ASSERT_TRUE(db.Execute(
        "CREATE TABLE cookies(creation_utc INTEGER NOT NULL, host_key TEXT "
        "NOT NULL, top_frame_site_key TEXT NOT NULL, name TEXT NOT NULL, "
        "value TEXT NOT NULL, encrypted_value BLOB DEFAULT '', path TEXT NOT "
        "NULL, expires_utc INTEGER NOT NULL, is_secure INTEGER NOT NULL, "
        "is_httponly INTEGER NOT NULL, last_access_utc INTEGER NOT NULL, "
        "has_expires INTEGER NOT NULL DEFAULT 1, is_persistent INTEGER NOT "
        "NULL DEFAULT 1, priority INTEGER NOT NULL DEFAULT 1, samesite "
        "INTEGER NOT NULL DEFAULT -1, source_scheme INTEGER NOT NULL DEFAULT "
        "0, source_port INTEGER NOT NULL DEFAULT -1, last_update_utc INTEGER "
        "NOT NULL DEFAULT 0)"));
    sql::Statement s(db.GetUniqueStatement(
        "INSERT INTO cookies (creation_utc, host_key, top_frame_site_key, "
        "name, value, path, expires_utc, is_secure, is_httponly, "
        "last_access_utc) VALUES (?, 'v18.example', '', 'v18', 'value', '/', "
        "0, 0, 0, ?)"));
    s.BindInt64(0, Chromium(now));
    s.BindInt64(1, Chromium(now));
    ASSERT_TRUE(s.Run());
  }
  cookies = ReadCookies(v18, Keys(), now);
  ASSERT_EQ(1u, cookies.size());
  EXPECT_EQ("value", cookies[0].Value());
  EXPECT_EQ(net::CookieSourceType::kOther, cookies[0].SourceType());
  EXPECT_FALSE(cookies[0].IsPartitioned());
}

TEST(KoanChromiumSiteDataTest, CookiesFile) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath profile = dir.GetPath();
  EXPECT_EQ(profile.AppendASCII("Cookies"), CookiesFileOf(profile));
  ASSERT_TRUE(base::CreateDirectory(profile.AppendASCII("Network")));
  ASSERT_TRUE(base::WriteFile(
      profile.AppendASCII("Network").AppendASCII("Cookies"), ""));
  EXPECT_EQ(profile.AppendASCII("Network").AppendASCII("Cookies"),
            CookiesFileOf(profile));
}

TEST(KoanChromiumSiteDataTest, SourceUrls) {
  const auto url = [](const char* domain, bool secure,
                      net::CookieSourceScheme scheme, int port) {
    std::unique_ptr<net::CanonicalCookie> cookie =
        net::CanonicalCookie::FromStorage(
            "n", "v", domain, "/", base::Time::Now(), base::Time(),
            base::Time(), base::Time(), secure, false,
            net::CookieSameSite::UNSPECIFIED, net::COOKIE_PRIORITY_DEFAULT,
            std::nullopt, scheme, port, net::CookieSourceType::kHTTP,
            net::CanonicalCookieFromStorageCallSite::kTests);
    EXPECT_TRUE(cookie);
    return cookie ? CookieSourceUrl(*cookie) : GURL();
  };
  EXPECT_EQ(GURL("https://example.com/"),
            url(".example.com", true, net::CookieSourceScheme::kSecure, 443));
  EXPECT_EQ(GURL("https://example.com/"),
            url("example.com", false, net::CookieSourceScheme::kSecure, -1));
  EXPECT_EQ(GURL("http://127.0.0.1:8080/"),
            url("127.0.0.1", false, net::CookieSourceScheme::kNonSecure, 8080));
  EXPECT_EQ(GURL("http://localhost/"),
            url("localhost", false, net::CookieSourceScheme::kUnset, 80));
}

// "Last Version" first, then the profile's Preferences.
TEST(KoanChromiumSiteDataTest, SourceMajorVersion) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath user_data = dir.GetPath();
  const base::FilePath profile = user_data.AppendASCII("Default");
  ASSERT_TRUE(base::CreateDirectory(profile));
  EXPECT_EQ(std::nullopt, SourceChromiumMajorVersion(user_data, profile));

  ASSERT_TRUE(base::WriteFile(
      profile.AppendASCII("Preferences"),
      R"({"extensions": {"last_chrome_version": "143.0.7499.40"}})"));
  EXPECT_EQ(143, SourceChromiumMajorVersion(user_data, profile));

  ASSERT_TRUE(base::WriteFile(user_data.AppendASCII("Last Version"),
                              "158.0.8127.18\n"));
  EXPECT_EQ(158, SourceChromiumMajorVersion(user_data, profile));

  // Not a version: the Preferences say.
  ASSERT_TRUE(base::WriteFile(user_data.AppendASCII("Last Version"), "x"));
  EXPECT_EQ(143, SourceChromiumMajorVersion(user_data, profile));
}

// Everything from a browser at most as new as Koan; from a newer one (or
// one of no known version), only what has no newer schema to fear.
TEST(KoanChromiumSiteDataTest, StorageFolders) {
  using testing::UnorderedElementsAre;
  EXPECT_THAT(StorageFoldersToCopy(143, 158),
              UnorderedElementsAre("Local Storage", "File System", "IndexedDB",
                                   "Service Worker", "WebStorage"));
  EXPECT_THAT(StorageFoldersToCopy(158, 158),
              UnorderedElementsAre("Local Storage", "File System", "IndexedDB",
                                   "Service Worker", "WebStorage"));
  EXPECT_THAT(StorageFoldersToCopy(159, 158),
              UnorderedElementsAre("Local Storage", "File System"));
  EXPECT_THAT(StorageFoldersToCopy(std::nullopt, 158),
              UnorderedElementsAre("Local Storage", "File System"));
}

// The folders asked for, as they are; nothing else, and never a link, a
// pipe or what a link points to.
TEST(KoanChromiumSiteDataTest, CopiesStorageFolders) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath from = dir.GetPath().AppendASCII("Default");
  const base::FilePath to = dir.GetPath().AppendASCII("partition");
  const base::FilePath leveldb =
      from.AppendASCII("Local Storage").AppendASCII("leveldb");
  ASSERT_TRUE(base::CreateDirectory(leveldb));
  ASSERT_TRUE(base::WriteFile(leveldb.AppendASCII("000003.log"), "log"));
  ASSERT_TRUE(base::WriteFile(leveldb.AppendASCII("CURRENT"), "MANIFEST-1"));
  const base::FilePath idb =
      from.AppendASCII("IndexedDB")
          .AppendASCII("https_example.com_0.indexeddb.leveldb");
  ASSERT_TRUE(base::CreateDirectory(idb));
  ASSERT_TRUE(base::WriteFile(idb.AppendASCII("000001.ldb"), "idb"));
  ASSERT_TRUE(base::CreateDirectory(from.AppendASCII("Extension State")));
  const base::FilePath outside = dir.GetPath().AppendASCII("outside");
  ASSERT_TRUE(base::CreateDirectory(outside));
  ASSERT_TRUE(base::WriteFile(outside.AppendASCII("secret"), "secret"));
#if BUILDFLAG(IS_POSIX)
  ASSERT_TRUE(base::CreateSymbolicLink(outside.AppendASCII("secret"),
                                       leveldb.AppendASCII("link")));
  ASSERT_TRUE(base::CreateSymbolicLink(outside, leveldb.AppendASCII("dir")));
  ASSERT_EQ(0, mkfifo(leveldb.AppendASCII("fifo").value().c_str(), 0600));
#endif

  const std::vector<std::string> folders = {"Local Storage", "IndexedDB",
                                            "File System"};
  ASSERT_TRUE(CopyStorageFolders(from, to, folders));
  const base::FilePath copied =
      to.AppendASCII("Local Storage").AppendASCII("leveldb");
  std::string contents;
  ASSERT_TRUE(
      base::ReadFileToString(copied.AppendASCII("000003.log"), &contents));
  EXPECT_EQ("log", contents);
  ASSERT_TRUE(base::ReadFileToString(copied.AppendASCII("CURRENT"), &contents));
  EXPECT_EQ("MANIFEST-1", contents);
  EXPECT_TRUE(
      base::PathExists(to.AppendASCII("IndexedDB")
                           .AppendASCII("https_example.com_0.indexeddb.leveldb")
                           .AppendASCII("000001.ldb")));
  EXPECT_FALSE(base::PathExists(to.AppendASCII("File System")));
  EXPECT_FALSE(base::PathExists(to.AppendASCII("Extension State")));
  EXPECT_FALSE(base::PathExists(copied.AppendASCII("link")));
  EXPECT_FALSE(base::PathExists(copied.AppendASCII("dir")));
  EXPECT_FALSE(base::PathExists(copied.AppendASCII("fifo")));
  // The source is as it was.
  EXPECT_TRUE(base::PathExists(leveldb.AppendASCII("000003.log")));
}

// A profile's cookies go where its Space's tabs open: the same names as
// ChromiumProfileSpaces() gives the Spaces' profiles.
TEST(KoanChromiumSiteDataTest, KoanProfileNames) {
  const std::vector<ArcProfile> profiles = {
      {.dir = "Default", .name = u" Personal "},
      {.dir = "Profile 1", .name = u""},
      {.dir = "Profile 2", .name = u"Work"}};
  const ImportedSpaces plan = ChromiumProfileSpaces(profiles);
  ASSERT_EQ(profiles.size(), plan.spaces.size());
  for (size_t i = 0; i < profiles.size(); ++i) {
    EXPECT_EQ(plan.spaces[i].profile,
              KoanProfileName(profiles[i].dir, profiles[i].name));
  }
  EXPECT_EQ(u"Personal", KoanProfileName("Default", u" Personal "));
  EXPECT_EQ(u"Profile 1", KoanProfileName("Profile 1", u"  "));
}

}  // namespace koan::importer
