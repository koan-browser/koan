// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_chromium_settings_reader.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/strings/strcat.h"
#include "crypto/aes_cbc.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::importer {

namespace {

// A test card number (no real card has it).
constexpr char kCardNumber[] = "4111111111111111";
constexpr char16_t kCardNumber16[] = u"4111111111111111";
constexpr char kIban[] = "DE91100000000123456789";

// `text` as os_crypt stores it: "v10" and AES-128-CBC with a 16-space IV.
std::vector<uint8_t> Encrypt(const SafeStorageKey& key, std::string_view text) {
  static constexpr std::array<uint8_t, 16> kIv = {' ', ' ', ' ', ' ', ' ', ' ',
                                                  ' ', ' ', ' ', ' ', ' ', ' ',
                                                  ' ', ' ', ' ', ' '};
  std::vector<uint8_t> value = {'v', '1', '0'};
  std::vector<uint8_t> body =
      crypto::aes_cbc::Encrypt(key, kIv, base::as_byte_span(text));
  value.insert(value.end(), body.begin(), body.end());
  return value;
}

// A Preferences file as Chromium 14x writes one, with the values the import
// brings and some it leaves.
constexpr char kPreferences[] = R"({
  "default_search_provider_data": {"template_url_data": {
    "short_name": "DuckDuckGo", "keyword": "duckduckgo.com",
    "url": "https://duckduckgo.com/?q={searchTerms}",
    "suggestions_url": "https://duckduckgo.com/ac/?q={searchTerms}&type=list",
    "favicon_url": "https://duckduckgo.com/favicon.ico",
    "prepopulate_id": 92, "synced_guid": "ddg"}},
  "default_search_provider": {"guid": "ddg"},
  "profile": {"content_settings": {"exceptions": {
    "media_stream_camera": {
      "https://meet.example:443,*": {"last_modified": "1", "setting": 1},
      "https://once.example:443,*": {"setting": 1, "model": 3},
      "https://soon.example:443,*": {"setting": 1,
                                      "expiration": "13400000000000000"}},
    "notifications": {"https://news.example:443,*": {"setting": 2,
                                                     "expiration": "0"}},
    "site_engagement": {"https://news.example:443,*": {
      "setting": {"rawScore": 4.5}}},
    "popups": {"[*.]ads.example": {"setting": 2}}}}},
  "partition": {
    "default_zoom_level": {"x": 1.0, "x2f": 3.0},
    "per_host_zoom_levels": {
      "x": {"docs.example": {"zoom_level": 2.0, "last_modified": "1"},
            "old.example": -1.0, "bad/host": 1.0, "far.example": 99.0},
      "x2f": {"other.example": 1.0}}},
  "download": {"default_directory": "/home/ana/Downloads",
               "prompt_for_download": true},
  "session": {"restore_on_startup": 4,
              "startup_urls": ["https://start.example/", "chrome://settings",
                               "javascript:void"]},
  "intl": {"accept_languages": "de,en-US,fr", "selected_languages": "en-US,fr, de"},
  "translate": {"enabled": false},
  "translate_blocked_languages": ["fr", "<script>", "de"]
})";

void CreateKeywords(sql::Database& db) {
  ASSERT_TRUE(db.Execute(
      "CREATE TABLE keywords (id INTEGER PRIMARY KEY, short_name VARCHAR NOT "
      "NULL, keyword VARCHAR NOT NULL, favicon_url VARCHAR NOT NULL, url "
      "VARCHAR NOT NULL, suggest_url VARCHAR, prepopulate_id INTEGER DEFAULT "
      "0, sync_guid VARCHAR)"));
}

}  // namespace

TEST(KoanChromiumSettingsReaderTest, Preferences) {
  const PreferencesSettings settings = ParsePreferences(kPreferences);

  ASSERT_TRUE(settings.default_search);
  EXPECT_EQ(u"DuckDuckGo", settings.default_search->short_name);
  EXPECT_EQ(u"duckduckgo.com", settings.default_search->keyword);
  EXPECT_EQ("https://duckduckgo.com/?q={searchTerms}",
            settings.default_search->url);
  EXPECT_EQ("https://duckduckgo.com/ac/?q={searchTerms}&type=list",
            settings.default_search->suggestions_url);
  EXPECT_EQ(92, settings.default_search->prepopulate_id);
  // Found in Preferences: no Web Data row needed.
  EXPECT_TRUE(settings.default_search_guid.empty());

  // Lasting exceptions only (not a one-time or expiring grant), with a
  // ContentSetting value (not the browser's own records); "*" for a missing
  // secondary pattern.
  ASSERT_EQ(3u, settings.site_exceptions.size());
  const auto find = [&](std::string_view type) -> const SiteException* {
    for (const SiteException& exception : settings.site_exceptions) {
      if (exception.type == type) {
        return &exception;
      }
    }
    return nullptr;
  };
  const SiteException* camera = find("media_stream_camera");
  ASSERT_TRUE(camera);
  EXPECT_EQ("https://meet.example:443", camera->primary_pattern);
  EXPECT_EQ("*", camera->secondary_pattern);
  EXPECT_EQ(1, camera->setting);
  ASSERT_TRUE(find("notifications"));
  EXPECT_EQ(2, find("notifications")->setting);
  ASSERT_TRUE(find("popups"));
  EXPECT_EQ("[*.]ads.example", find("popups")->primary_pattern);
  EXPECT_EQ("*", find("popups")->secondary_pattern);
  EXPECT_FALSE(find("site_engagement"));

  // The default partition's ("x"), both formats; not a bad host or level.
  ASSERT_EQ(2u, settings.zoom_levels.size());
  EXPECT_EQ("docs.example", settings.zoom_levels[0].host);
  EXPECT_EQ(2.0, settings.zoom_levels[0].level);
  EXPECT_EQ("old.example", settings.zoom_levels[1].host);
  EXPECT_EQ(-1.0, settings.zoom_levels[1].level);
  EXPECT_EQ(1.0, settings.default_zoom_level);

  EXPECT_EQ(base::FilePath("/home/ana/Downloads"), settings.download_directory);
  EXPECT_EQ(true, settings.prompt_for_download);
  // "Open specific pages" (4) as Koan's "Continue and open pages" (6).
  EXPECT_EQ(6, settings.restore_on_startup);
  EXPECT_EQ(std::vector<std::string>{"https://start.example/"},
            settings.startup_urls);
  // The user's list, not the accept-languages derived from it.
  EXPECT_EQ("en-US,fr,de", settings.selected_languages);
  EXPECT_EQ(false, settings.translate_enabled);
  EXPECT_EQ((std::vector<std::string>{"fr", "de"}),
            settings.translate_blocked_languages);
}

// What Chromium leaves out of Preferences (its defaults) stays unset; values
// that don't fit are left out one by one.
TEST(KoanChromiumSettingsReaderTest, PreferencesDefaultsAndBadValues) {
  const PreferencesSettings empty = ParsePreferences("{}");
  EXPECT_FALSE(empty.default_search);
  EXPECT_TRUE(empty.site_exceptions.empty());
  EXPECT_FALSE(empty.default_zoom_level);
  EXPECT_FALSE(empty.download_directory);
  EXPECT_FALSE(empty.prompt_for_download);
  EXPECT_FALSE(empty.restore_on_startup);
  EXPECT_FALSE(empty.selected_languages);
  EXPECT_FALSE(empty.translate_enabled);
  EXPECT_FALSE(ParsePreferences("not json").default_search);

  const PreferencesSettings bad = ParsePreferences(R"({
    "default_search_provider_data": {"template_url_data": {
      "short_name": "Evil", "keyword": "e", "url": "javascript:void"}},
    "default_search_provider": {"guid": "row-guid"},
    "download": {"default_directory": "relative/folder"},
    "session": {"restore_on_startup": 5},
    "intl": {"selected_languages": "en,<b>"}})");
  // A script isn't an engine; the guid then names Web Data's row.
  EXPECT_FALSE(bad.default_search);
  EXPECT_EQ("row-guid", bad.default_search_guid);
  EXPECT_FALSE(bad.download_directory);
  // "New Tab page" would turn off Koan's session restore.
  EXPECT_FALSE(bad.restore_on_startup);
  EXPECT_FALSE(bad.selected_languages);
  // Without the list, the accept-languages.
  EXPECT_EQ("fr,en",
            ParsePreferences(R"({"intl": {"accept_languages": "fr,en"}})")
                .selected_languages);

  // "Continue where you left off"; "Open specific pages" needs a page.
  EXPECT_EQ(1, ParsePreferences(R"({"session": {"restore_on_startup": 1}})")
                   .restore_on_startup);
  EXPECT_FALSE(ParsePreferences(R"({"session": {"restore_on_startup": 4}})")
                   .restore_on_startup);
  // Both, as they are.
  EXPECT_EQ(6, ParsePreferences(R"({"session": {"restore_on_startup": 6,
                                    "startup_urls": ["https://a.example/"]}})")
                   .restore_on_startup);
}

TEST(KoanChromiumSettingsReaderTest, SearchEngineByGuid) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath file = dir.GetPath().AppendASCII("Web Data");
  {
    sql::Database db(sql::Database::Tag("Test"));
    ASSERT_TRUE(db.Open(file));
    CreateKeywords(db);
    ASSERT_TRUE(db.Execute(
        "INSERT INTO keywords (short_name, keyword, favicon_url, url, "
        "suggest_url, prepopulate_id, sync_guid) VALUES "
        "('Kagi', 'kagi', 'https://kagi.com/favicon.ico', "
        "'https://kagi.com/search?q={searchTerms}', '', 0, 'kagi-guid'), "
        "('Bad', 'bad', '', 'file:///etc/passwd', '', 0, 'bad-guid')"));
  }
  const std::optional<DefaultSearchEngine> kagi =
      ReadSearchEngineByGuid(file, "kagi-guid");
  ASSERT_TRUE(kagi);
  EXPECT_EQ(u"Kagi", kagi->short_name);
  EXPECT_EQ(u"kagi", kagi->keyword);
  EXPECT_EQ("https://kagi.com/search?q={searchTerms}", kagi->url);
  EXPECT_EQ("https://kagi.com/favicon.ico", kagi->favicon_url);
  EXPECT_FALSE(ReadSearchEngineByGuid(file, "bad-guid"));
  EXPECT_FALSE(ReadSearchEngineByGuid(file, "missing"));
  EXPECT_FALSE(ReadSearchEngineByGuid(file, ""));
}

// Chromium 124 and later keep every address in addresses and
// address_type_tokens.
TEST(KoanChromiumSettingsReaderTest, Addresses) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath file = dir.GetPath().AppendASCII("Web Data");
  {
    sql::Database db(sql::Database::Tag("Test"));
    ASSERT_TRUE(db.Open(file));
    ASSERT_TRUE(db.Execute(
        "CREATE TABLE addresses (guid VARCHAR PRIMARY KEY, record_type "
        "INTEGER, use_count INTEGER NOT NULL DEFAULT 0, use_date INTEGER NOT "
        "NULL DEFAULT 0, date_modified INTEGER NOT NULL DEFAULT 0, "
        "language_code VARCHAR, label VARCHAR, initial_creator_id INTEGER "
        "DEFAULT 0, last_modifier_id INTEGER DEFAULT 0)"));
    ASSERT_TRUE(db.Execute(
        "CREATE TABLE address_type_tokens (guid VARCHAR, type INTEGER, value "
        "VARCHAR, verification_status INTEGER DEFAULT 0, observations BLOB, "
        "PRIMARY KEY (guid, type))"));
    ASSERT_TRUE(db.Execute(
        "INSERT INTO addresses (guid, record_type, use_count, use_date, "
        "language_code) VALUES "
        "('a1', 0, 3, 1700000000, 'de'), ('empty', 0, 0, 0, '')"));
    // NAME_FULL (7), ADDRESS_HOME_CITY (33), ADDRESS_HOME_COUNTRY (36).
    ASSERT_TRUE(db.Execute(
        "INSERT INTO address_type_tokens (guid, type, value, "
        "verification_status) VALUES "
        "('a1', 7, 'Ana Example', 4), ('a1', 33, 'Berlin', 4), "
        "('a1', 36, 'DE', 0), ('a1', 9, '', 0), ('stray', 7, 'Nobody', 0)"));
  }
  const std::vector<ImportedAddress> addresses = ReadAddresses(file);
  ASSERT_EQ(1u, addresses.size());
  EXPECT_EQ("a1", addresses[0].guid);
  EXPECT_EQ("de", addresses[0].language_code);
  EXPECT_EQ(3, addresses[0].use_count);
  EXPECT_EQ(base::Time::FromTimeT(1700000000), addresses[0].use_date);
  ASSERT_EQ(3u, addresses[0].tokens.size());
  EXPECT_EQ(7, addresses[0].tokens[0].type);
  EXPECT_EQ(u"Ana Example", addresses[0].tokens[0].value);
  EXPECT_EQ(4, addresses[0].tokens[0].verification_status);

  EXPECT_TRUE(ReadAddresses(dir.GetPath().AppendASCII("missing")).empty());
}

// Before Chromium 124, the local addresses had tables of their own.
TEST(KoanChromiumSettingsReaderTest, LocalAddresses) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath file = dir.GetPath().AppendASCII("Web Data");
  {
    sql::Database db(sql::Database::Tag("Test"));
    ASSERT_TRUE(db.Open(file));
    ASSERT_TRUE(db.Execute(
        "CREATE TABLE local_addresses (guid VARCHAR PRIMARY KEY, use_count "
        "INTEGER NOT NULL DEFAULT 0, use_date INTEGER NOT NULL DEFAULT 0, "
        "date_modified INTEGER NOT NULL DEFAULT 0, language_code VARCHAR, "
        "label VARCHAR)"));
    ASSERT_TRUE(db.Execute(
        "CREATE TABLE local_addresses_type_tokens (guid VARCHAR, type "
        "INTEGER, value VARCHAR, verification_status INTEGER DEFAULT 0, "
        "observations BLOB, PRIMARY KEY (guid, type))"));
    ASSERT_TRUE(
        db.Execute("INSERT INTO local_addresses (guid, use_count, use_date, "
                   "language_code) VALUES ('old', 1, 0, 'en')"));
    ASSERT_TRUE(db.Execute(
        "INSERT INTO local_addresses_type_tokens (guid, type, value) VALUES "
        "('old', 9, 'ana@example.com')"));
  }
  const std::vector<ImportedAddress> addresses = ReadAddresses(file);
  ASSERT_EQ(1u, addresses.size());
  ASSERT_EQ(1u, addresses[0].tokens.size());
  EXPECT_EQ(u"ana@example.com", addresses[0].tokens[0].value);
}

// Cards and IBANs are decrypted with the passwords' keys, asked for once and
// only when there is one; one that doesn't decrypt is left out.
TEST(KoanChromiumSettingsReaderTest, PaymentMethods) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath file = dir.GetPath().AppendASCII("Web Data");
  const std::vector<PasswordKey> keys = MacPasswordKeys("peanuts");
  {
    sql::Database db(sql::Database::Tag("Test"));
    ASSERT_TRUE(db.Open(file));
    ASSERT_TRUE(db.Execute(
        "CREATE TABLE credit_cards (guid VARCHAR PRIMARY KEY, name_on_card "
        "VARCHAR, expiration_month INTEGER, expiration_year INTEGER, "
        "card_number_encrypted BLOB, date_modified INTEGER NOT NULL DEFAULT "
        "0, origin VARCHAR DEFAULT '', use_count INTEGER NOT NULL DEFAULT 0, "
        "use_date INTEGER NOT NULL DEFAULT 0, billing_address_id VARCHAR, "
        "nickname VARCHAR)"));
    sql::Statement card(db.GetUniqueStatement(
        "INSERT INTO credit_cards (guid, name_on_card, expiration_month, "
        "expiration_year, card_number_encrypted, use_count, use_date, "
        "nickname) VALUES ('c1', 'Ana Example', 12, 2031, ?, 2, 1700000000, "
        "'Travel'), ('c2', 'Wrong key', 1, 2030, ?, 0, 0, '')"));
    card.BindBlob(0, Encrypt(keys[0].key, kCardNumber));
    card.BindBlob(1, Encrypt(DeriveSafeStorageKey("other"), kCardNumber));
    ASSERT_TRUE(card.Run());
    ASSERT_TRUE(db.Execute(
        "CREATE TABLE local_ibans (guid VARCHAR PRIMARY KEY, use_count "
        "INTEGER NOT NULL DEFAULT 0, use_date INTEGER NOT NULL DEFAULT 0, "
        "value_encrypted VARCHAR, nickname VARCHAR)"));
    sql::Statement iban(db.GetUniqueStatement(
        "INSERT INTO local_ibans (guid, value_encrypted, nickname) VALUES "
        "('i1', ?, 'Rent')"));
    iban.BindBlob(0, Encrypt(keys[0].key, kIban));
    ASSERT_TRUE(iban.Run());
  }
  int asked = 0;
  const PaymentMethods methods =
      ReadPaymentMethods(file, [&]() -> base::span<const PasswordKey> {
        ++asked;
        return keys;
      });
  EXPECT_EQ(1, asked);
  ASSERT_EQ(1u, methods.cards.size());
  EXPECT_EQ(kCardNumber16, methods.cards[0].number);
  EXPECT_EQ(u"Ana Example", methods.cards[0].name_on_card);
  EXPECT_EQ(12, methods.cards[0].expiration_month);
  EXPECT_EQ(2031, methods.cards[0].expiration_year);
  EXPECT_EQ(u"Travel", methods.cards[0].nickname);
  EXPECT_EQ(2, methods.cards[0].use_count);
  ASSERT_EQ(1u, methods.ibans.size());
  EXPECT_EQ(u"DE91100000000123456789", methods.ibans[0].value);
  EXPECT_EQ(u"Rent", methods.ibans[0].nickname);

  // Without cards or IBANs the keychain isn't asked.
  const base::FilePath plain = dir.GetPath().AppendASCII("Plain");
  {
    sql::Database db(sql::Database::Tag("Test"));
    ASSERT_TRUE(db.Open(plain));
    CreateKeywords(db);
  }
  asked = 0;
  EXPECT_TRUE(ReadPaymentMethods(plain, [&]() -> base::span<const PasswordKey> {
                ++asked;
                return keys;
              }).cards.empty());
  EXPECT_EQ(0, asked);
}

// A profile folder: Preferences and Web Data together; a download folder
// that isn't on this machine is left out.
TEST(KoanChromiumSettingsReaderTest, BrowserSettings) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath downloads = dir.GetPath().AppendASCII("Downloads");
  ASSERT_TRUE(base::CreateDirectory(downloads));
  ASSERT_TRUE(base::WriteFile(
      dir.GetPath().AppendASCII("Preferences"),
      base::StrCat({R"({"default_search_provider": {"guid": "kagi-guid"},
                       "download": {"default_directory": ")",
                    downloads.AsUTF8Unsafe(), R"("}})"})));
  {
    sql::Database db(sql::Database::Tag("Test"));
    ASSERT_TRUE(db.Open(dir.GetPath().AppendASCII("Web Data")));
    CreateKeywords(db);
    ASSERT_TRUE(db.Execute(
        "INSERT INTO keywords (short_name, keyword, favicon_url, url, "
        "sync_guid) VALUES ('Kagi', 'kagi', '', "
        "'https://kagi.com/search?q={searchTerms}', 'kagi-guid')"));
  }
  const auto no_keys = []() -> base::span<const PasswordKey> { return {}; };
  BrowserSettings settings = ReadBrowserSettings(dir.GetPath(), no_keys);
  ASSERT_TRUE(settings.preferences.default_search);
  EXPECT_EQ(u"kagi", settings.preferences.default_search->keyword);
  EXPECT_EQ(downloads, settings.preferences.download_directory);

  ASSERT_TRUE(base::WriteFile(
      dir.GetPath().AppendASCII("Preferences"),
      R"({"download": {"default_directory": "/no/such/koan/folder"}})"));
  EXPECT_FALSE(ReadBrowserSettings(dir.GetPath(), no_keys)
                   .preferences.download_directory);
}

// "All profiles": the first profile's single settings, every profile's
// per-site values and saved data, once each.
TEST(KoanChromiumSettingsReaderTest, Merge) {
  BrowserSettings first;
  first.preferences.selected_languages = "de";
  first.preferences.site_exceptions = {
      {.type = "popups", .primary_pattern = "a", .secondary_pattern = "*"}};
  first.preferences.zoom_levels = {{.host = "a.example", .level = 1}};
  first.payment_methods.cards = {{.number = kCardNumber16}};
  BrowserSettings second;
  second.preferences.selected_languages = "fr";
  second.preferences.prompt_for_download = true;
  second.preferences.site_exceptions = {
      {.type = "popups", .primary_pattern = "a", .secondary_pattern = "*"},
      {.type = "popups", .primary_pattern = "b", .secondary_pattern = "*"}};
  second.preferences.zoom_levels = {{.host = "a.example", .level = 2},
                                    {.host = "b.example", .level = 3}};
  second.addresses = {{.guid = "x"}};
  second.payment_methods.cards = {{.number = kCardNumber16},
                                  {.number = u"5555555555554444"}};

  BrowserSettings merged;
  MergeBrowserSettings(std::move(first), merged);
  MergeBrowserSettings(std::move(second), merged);
  EXPECT_EQ("de", merged.preferences.selected_languages);
  EXPECT_EQ(true, merged.preferences.prompt_for_download);
  ASSERT_EQ(2u, merged.preferences.site_exceptions.size());
  EXPECT_EQ("b", merged.preferences.site_exceptions[1].primary_pattern);
  ASSERT_EQ(2u, merged.preferences.zoom_levels.size());
  EXPECT_EQ(1, merged.preferences.zoom_levels[0].level);
  EXPECT_EQ(1u, merged.addresses.size());
  EXPECT_EQ(2u, merged.payment_methods.cards.size());
}

}  // namespace koan::importer
