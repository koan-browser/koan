// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_chromium_settings_reader.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <utility>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/json/json_reader.h"
#include "base/strings/strcat.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "chrome/common/pref_names.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "url/gurl.h"

namespace koan::importer {

namespace {

// As the other reads of the source's files (koan_chromium_profile_reader.cc).
inline constexpr sql::Database::Tag kDatabaseTag{"FirefoxImporter"};

// A Preferences file is a few MB at most; a larger one isn't read.
constexpr size_t kMaxPreferencesBytes = 64 * 1024 * 1024;

// Startup URLs past this many are left out (a hostile file).
constexpr size_t kMaxStartupUrls = 100;

// Chromium's zoom levels are within 25% to 500% (blink's page_zoom.h):
// about -7.6 to 8.8 as levels (powers of 1.2).
constexpr double kMaxZoomLevel = 10;

// ChromeZoomLevelPrefs' key of the default partition (the profile's own
// storage; Koan's containers have their own): "x" and the hex of its empty
// relative path. koan_import_browsertest.cc checks it against upstream's.
constexpr char kDefaultPartitionKey[] = "x";

// The keys of a default search engine's dictionary (DefaultSearchManager's
// kShortName...).
constexpr char kShortNameKey[] = "short_name";
constexpr char kKeywordKey[] = "keyword";
constexpr char kUrlKey[] = "url";
constexpr char kSuggestionsUrlKey[] = "suggestions_url";
constexpr char kFaviconUrlKey[] = "favicon_url";
constexpr char kPrepopulateIdKey[] = "prepopulate_id";

// The keys of a site exception (content_settings_pref.cc).
constexpr char kSettingKey[] = "setting";
constexpr char kExpirationKey[] = "expiration";
constexpr char kLifetimeKey[] = "lifetime";
constexpr char kSessionModelKey[] = "model";

// A language tag as Chromium keeps them ("en", "en-US", "zh-Hant-TW").
bool IsLanguageTag(std::string_view tag) {
  const std::vector<std::string_view> parts = base::SplitStringPiece(
      tag, "-", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL);
  if (parts.empty() || parts[0].size() < 2 || parts[0].size() > 3 ||
      !std::ranges::all_of(parts[0], base::IsAsciiAlpha<char>)) {
    return false;
  }
  return std::ranges::all_of(parts, [](std::string_view part) {
    return !part.empty() && part.size() <= 8 &&
           std::ranges::all_of(part, base::IsAsciiAlphaNumeric<char>);
  });
}

bool IsHttpUrl(std::string_view url) {
  const GURL gurl(url);
  return gurl.is_valid() && gurl.SchemeIsHTTPOrHTTPS();
}

// An engine the writer can make the default: a prepopulated one (found by
// its id; its template may use Chromium's {google:baseURL}...) or a page's
// address with the search terms.
bool IsUsableEngine(const DefaultSearchEngine& engine) {
  return !engine.keyword.empty() && !engine.url.empty() &&
         (engine.prepopulate_id > 0 || IsHttpUrl(engine.url));
}

std::optional<DefaultSearchEngine> EngineFromDict(const base::DictValue& dict) {
  DefaultSearchEngine engine;
  const auto string_of = [&](const char* key) {
    const std::string* value = dict.FindString(key);
    return value ? *value : std::string();
  };
  engine.short_name = base::UTF8ToUTF16(string_of(kShortNameKey));
  engine.keyword = base::UTF8ToUTF16(string_of(kKeywordKey));
  engine.url = string_of(kUrlKey);
  engine.suggestions_url = string_of(kSuggestionsUrlKey);
  engine.favicon_url = string_of(kFaviconUrlKey);
  engine.prepopulate_id = dict.FindInt(kPrepopulateIdKey).value_or(0);
  if (!IsUsableEngine(engine)) {
    return std::nullopt;
  }
  return engine;
}

// Whether a site exception's dictionary is a lasting one.
bool IsLasting(const base::DictValue& rule) {
  for (const char* key : {kExpirationKey, kLifetimeKey}) {
    const std::string* value = rule.FindString(key);
    if (value && *value != "0") {
      return false;
    }
  }
  return rule.FindInt(kSessionModelKey).value_or(0) == 0;
}

void AddSiteExceptions(const base::DictValue& exceptions,
                       std::vector<SiteException>& out) {
  for (const auto [type, rules] : exceptions) {
    if (!rules.is_dict()) {
      continue;
    }
    for (const auto [patterns, value] : rules.GetDict()) {
      const base::DictValue* rule = value.GetIfDict();
      const std::optional<int> setting =
          rule ? rule->FindInt(kSettingKey) : std::nullopt;
      if (!setting || !IsLasting(*rule)) {
        continue;
      }
      // "primary,secondary" (content_settings_pref.cc); "*" without one.
      const size_t comma = patterns.find(',');
      SiteException& exception = out.emplace_back();
      exception.type = type;
      exception.primary_pattern = patterns.substr(0, comma);
      exception.secondary_pattern =
          comma == std::string::npos ? "*" : patterns.substr(comma + 1);
      exception.setting = *setting;
    }
  }
}

bool IsZoomLevel(double level) {
  return std::isfinite(level) && std::abs(level) <= kMaxZoomLevel;
}

void AddZoomLevels(const base::DictValue& hosts,
                   std::vector<HostZoomLevel>& out) {
  for (const auto [host, value] : hosts) {
    // A dictionary since Chromium 61, a number before
    // (ChromeZoomLevelPrefs::ExtractPerHostZoomLevels()).
    const std::optional<double> level =
        value.is_dict() ? value.GetDict().FindDouble("zoom_level")
                        : value.GetIfDouble();
    if (host.empty() || host.find_first_of("/ ") != std::string::npos ||
        !level || !IsZoomLevel(*level)) {
      continue;
    }
    out.push_back({.host = host, .level = *level});
  }
}

// The tokens of the addresses in `table` from `tokens_table`.
std::vector<ImportedAddress> ReadAddressTables(sql::Database& db,
                                               std::string_view table,
                                               std::string_view tokens_table) {
  std::vector<ImportedAddress> addresses;
  // Their dates are seconds since 1970 (address_autofill_table.cc).
  const std::string query = base::StrCat(
      {"SELECT guid, language_code, use_count, use_date FROM ", table});
  const std::string tokens_query = base::StrCat(
      {"SELECT guid, type, value, verification_status FROM ", tokens_table});
  if (!db.IsSQLValid(query) || !db.IsSQLValid(tokens_query)) {
    return addresses;
  }
  std::map<std::string, size_t> index_of;
  sql::Statement s(db.GetUniqueStatement(query));
  while (s.Step()) {
    ImportedAddress address;
    address.guid = s.ColumnString(0);
    if (address.guid.empty() || index_of.contains(address.guid)) {
      continue;
    }
    address.language_code = s.ColumnString(1);
    address.use_count = s.ColumnInt(2);
    address.use_date = base::Time::FromTimeT(s.ColumnInt64(3));
    index_of[address.guid] = addresses.size();
    addresses.push_back(std::move(address));
  }
  sql::Statement tokens(db.GetUniqueStatement(tokens_query));
  while (tokens.Step()) {
    const auto it = index_of.find(tokens.ColumnString(0));
    std::u16string value = tokens.ColumnString16(2);
    if (it == index_of.end() || value.empty()) {
      continue;
    }
    addresses[it->second].tokens.push_back(
        {.type = tokens.ColumnInt(1),
         .value = std::move(value),
         .verification_status = tokens.ColumnInt(3)});
  }
  std::erase_if(addresses, [](const ImportedAddress& address) {
    return address.tokens.empty();
  });
  return addresses;
}

}  // namespace

PreferencesSettings ParsePreferences(std::string_view json) {
  PreferencesSettings settings;
  std::optional<base::DictValue> prefs =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  if (!prefs) {
    return settings;
  }
  // The default search engine (DefaultSearchManager's
  // kDefaultSearchProviderDataPrefName, search_engines_pref_names.h'
  // kDefaultSearchProviderGUID; koan_chromium_settings_writer.cc checks the
  // names).
  if (const base::DictValue* data = prefs->FindDictByDottedPath(
          "default_search_provider_data.template_url_data")) {
    settings.default_search = EngineFromDict(*data);
  }
  if (!settings.default_search) {
    if (const std::string* guid =
            prefs->FindStringByDottedPath("default_search_provider.guid")) {
      settings.default_search_guid = *guid;
    }
  }
  if (const base::DictValue* exceptions =
          prefs->FindDictByDottedPath("profile.content_settings.exceptions")) {
    AddSiteExceptions(*exceptions, settings.site_exceptions);
  }
  if (const base::DictValue* partitions =
          prefs->FindDictByDottedPath(::prefs::kPartitionPerHostZoomLevels)) {
    if (const base::DictValue* hosts =
            partitions->FindDict(kDefaultPartitionKey)) {
      AddZoomLevels(*hosts, settings.zoom_levels);
    }
  }
  if (const base::DictValue* partitions =
          prefs->FindDictByDottedPath(::prefs::kPartitionDefaultZoomLevel)) {
    const std::optional<double> level =
        partitions->FindDouble(kDefaultPartitionKey);
    if (level && IsZoomLevel(*level)) {
      settings.default_zoom_level = level;
    }
  }
  if (const std::string* directory =
          prefs->FindStringByDottedPath(::prefs::kDownloadDefaultDirectory)) {
    const base::FilePath path = base::FilePath::FromUTF8Unsafe(*directory);
    if (path.IsAbsolute() && !path.ReferencesParent()) {
      settings.download_directory = path;
    }
  }
  settings.prompt_for_download =
      prefs->FindBoolByDottedPath(::prefs::kPromptForDownload);
  if (const base::ListValue* urls =
          prefs->FindListByDottedPath(::prefs::kURLsToRestoreOnStartup)) {
    for (const base::Value& url : *urls) {
      if (url.is_string() && IsHttpUrl(url.GetString()) &&
          settings.startup_urls.size() < kMaxStartupUrls) {
        settings.startup_urls.push_back(url.GetString());
      }
    }
  }
  // SessionStartupPref's kPrefValueLast (1), kPrefValueURLs (4) and
  // kPrefValueLastAndURLs (6) (the writer checks them); pages only with
  // pages. "Open specific pages" alone comes as both: Koan keeps restoring
  // the session (its default, which its Spaces rely on) and opens them too.
  const std::optional<int> startup =
      prefs->FindIntByDottedPath(::prefs::kRestoreOnStartup);
  if (startup == 1) {
    settings.restore_on_startup = 1;
  } else if ((startup == 4 || startup == 6) && !settings.startup_urls.empty()) {
    settings.restore_on_startup = 6;
  }
  // The user's list (language::prefs::kSelectedLanguages); accept-languages
  // is derived from it (and policy's), so only a fallback.
  for (const char* pref :
       {"intl.selected_languages", "intl.accept_languages"}) {
    const std::string* languages = prefs->FindStringByDottedPath(pref);
    if (!languages) {
      continue;
    }
    const std::vector<std::string_view> tags = base::SplitStringPiece(
        *languages, ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
    if (!tags.empty() && std::ranges::all_of(tags, &IsLanguageTag)) {
      settings.selected_languages = base::JoinString(tags, ",");
    }
    break;
  }
  settings.translate_enabled = prefs->FindBoolByDottedPath("translate.enabled");
  if (const base::ListValue* blocked =
          prefs->FindList("translate_blocked_languages")) {
    for (const base::Value& language : *blocked) {
      if (language.is_string() && IsLanguageTag(language.GetString())) {
        settings.translate_blocked_languages.push_back(language.GetString());
      }
    }
  }
  return settings;
}

std::optional<DefaultSearchEngine> ReadSearchEngineByGuid(
    const base::FilePath& web_data_file,
    std::string_view guid) {
  base::ScopedTempDir temp_dir;
  sql::Database db(kDatabaseTag);
  static constexpr char kQuery[] =
      "SELECT short_name, keyword, url, suggest_url, favicon_url, "
      "prepopulate_id FROM keywords WHERE sync_guid = ?";
  if (guid.empty() || !OpenCopy(web_data_file, temp_dir, db) ||
      !db.IsSQLValid(kQuery)) {
    return std::nullopt;
  }
  sql::Statement s(db.GetUniqueStatement(kQuery));
  s.BindString(0, guid);
  if (!s.Step()) {
    return std::nullopt;
  }
  DefaultSearchEngine engine;
  engine.short_name = s.ColumnString16(0);
  engine.keyword = s.ColumnString16(1);
  engine.url = s.ColumnString(2);
  engine.suggestions_url = s.ColumnString(3);
  engine.favicon_url = s.ColumnString(4);
  engine.prepopulate_id = s.ColumnInt(5);
  if (!IsUsableEngine(engine)) {
    return std::nullopt;
  }
  return engine;
}

std::vector<ImportedAddress> ReadAddresses(
    const base::FilePath& web_data_file) {
  base::ScopedTempDir temp_dir;
  sql::Database db(kDatabaseTag);
  if (!OpenCopy(web_data_file, temp_dir, db)) {
    return {};
  }
  // Chromium 124 and later; before, the local ones in their own tables.
  if (db.DoesTableExist("addresses")) {
    return ReadAddressTables(db, "addresses", "address_type_tokens");
  }
  return ReadAddressTables(db, "local_addresses",
                           "local_addresses_type_tokens");
}

PaymentMethods ReadPaymentMethods(
    const base::FilePath& web_data_file,
    base::FunctionRef<base::span<const PasswordKey>()> keys) {
  PaymentMethods methods;
  base::ScopedTempDir temp_dir;
  sql::Database db(kDatabaseTag);
  if (!OpenCopy(web_data_file, temp_dir, db)) {
    return methods;
  }
  // Asked once, for the first card or IBAN.
  std::optional<base::span<const PasswordKey>> decryption_keys;
  const auto decrypt = [&](base::span<const uint8_t> encrypted) {
    if (!decryption_keys) {
      decryption_keys = keys();
    }
    return DecryptPassword(encrypted, *decryption_keys);
  };
  // Dates in seconds since 1970 (payments_autofill_table.cc).
  static constexpr char kCards[] =
      "SELECT name_on_card, expiration_month, expiration_year, "
      "card_number_encrypted, nickname, use_count, use_date FROM credit_cards";
  if (db.IsSQLValid(kCards)) {
    sql::Statement s(db.GetUniqueStatement(kCards));
    while (s.Step()) {
      std::optional<std::u16string> number = decrypt(s.ColumnBlob(3));
      if (!number || number->empty()) {
        continue;
      }
      ImportedCard& card = methods.cards.emplace_back();
      card.number = std::move(*number);
      card.name_on_card = s.ColumnString16(0);
      card.expiration_month = s.ColumnInt(1);
      card.expiration_year = s.ColumnInt(2);
      card.nickname = s.ColumnString16(4);
      card.use_count = s.ColumnInt(5);
      card.use_date = base::Time::FromTimeT(s.ColumnInt64(6));
    }
  }
  static constexpr char kIbans[] =
      "SELECT value_encrypted, nickname FROM local_ibans";
  if (db.IsSQLValid(kIbans)) {
    sql::Statement s(db.GetUniqueStatement(kIbans));
    while (s.Step()) {
      std::optional<std::u16string> value = decrypt(s.ColumnBlob(0));
      if (!value || value->empty()) {
        continue;
      }
      methods.ibans.push_back(
          {.value = std::move(*value), .nickname = s.ColumnString16(1)});
    }
  }
  return methods;
}

BrowserSettings ReadBrowserSettings(
    const base::FilePath& profile_dir,
    base::FunctionRef<base::span<const PasswordKey>()> keys) {
  BrowserSettings settings;
  std::string json;
  if (base::ReadFileToStringWithMaxSize(profile_dir.AppendASCII("Preferences"),
                                        &json, kMaxPreferencesBytes)) {
    settings.preferences = ParsePreferences(json);
  }
  PreferencesSettings& prefs = settings.preferences;
  const base::FilePath web_data = profile_dir.AppendASCII("Web Data");
  if (!prefs.default_search && !prefs.default_search_guid.empty()) {
    prefs.default_search =
        ReadSearchEngineByGuid(web_data, prefs.default_search_guid);
  }
  // A folder of the source's machine that isn't one here (another user's,
  // a disk not mounted) or, in Koan's Flatpak, one it can't write to.
  if (prefs.download_directory &&
      (!base::DirectoryExists(*prefs.download_directory) ||
       !base::PathIsWritable(*prefs.download_directory))) {
    prefs.download_directory.reset();
  }
  settings.addresses = ReadAddresses(web_data);
  settings.payment_methods = ReadPaymentMethods(web_data, keys);
  return settings;
}

void MergeBrowserSettings(BrowserSettings other, BrowserSettings& settings) {
  PreferencesSettings& to = settings.preferences;
  PreferencesSettings& from = other.preferences;
  const auto take = [](auto& value, auto& other_value) {
    if (!value && other_value) {
      value = std::move(other_value);
    }
  };
  take(to.default_search, from.default_search);
  take(to.default_zoom_level, from.default_zoom_level);
  take(to.download_directory, from.download_directory);
  take(to.prompt_for_download, from.prompt_for_download);
  if (!to.restore_on_startup && from.restore_on_startup) {
    to.restore_on_startup = from.restore_on_startup;
    to.startup_urls = std::move(from.startup_urls);
  }
  take(to.selected_languages, from.selected_languages);
  if (!to.translate_enabled && from.translate_enabled) {
    to.translate_enabled = from.translate_enabled;
    to.translate_blocked_languages =
        std::move(from.translate_blocked_languages);
  }
  for (SiteException& exception : from.site_exceptions) {
    if (std::ranges::none_of(to.site_exceptions, [&](const SiteException& e) {
          return e.type == exception.type &&
                 e.primary_pattern == exception.primary_pattern &&
                 e.secondary_pattern == exception.secondary_pattern;
        })) {
      to.site_exceptions.push_back(std::move(exception));
    }
  }
  for (HostZoomLevel& zoom : from.zoom_levels) {
    if (!std::ranges::contains(to.zoom_levels, zoom.host,
                               &HostZoomLevel::host)) {
      to.zoom_levels.push_back(std::move(zoom));
    }
  }
  for (ImportedAddress& address : other.addresses) {
    if (!std::ranges::contains(settings.addresses, address.guid,
                               &ImportedAddress::guid)) {
      settings.addresses.push_back(std::move(address));
    }
  }
  for (ImportedCard& card : other.payment_methods.cards) {
    if (!std::ranges::contains(settings.payment_methods.cards, card.number,
                               &ImportedCard::number)) {
      settings.payment_methods.cards.push_back(std::move(card));
    }
  }
  for (ImportedIban& iban : other.payment_methods.ibans) {
    if (!std::ranges::contains(settings.payment_methods.ibans, iban.value,
                               &ImportedIban::value)) {
      settings.payment_methods.ibans.push_back(std::move(iban));
    }
  }
}

}  // namespace koan::importer
