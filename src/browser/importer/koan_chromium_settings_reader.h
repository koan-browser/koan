// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_SETTINGS_READER_H_
#define KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_SETTINGS_READER_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/functional/function_ref.h"
#include "base/time/time.h"
#include "koan/browser/importer/koan_chromium_profile_reader.h"

// "Settings and site permissions" (kSettingsImportItem, #647): what a
// Chromium-based browser's profile keeps in its Preferences file (default
// search engine, site exceptions, zoom levels, downloads, startup, languages)
// and its Web Data (addresses, cards, IBANs), read into plain values for
// koan_chromium_settings_writer.h. Pure and blocking, on the thread pool;
// unit-tested in //koan/test:koan_unittests. The source's files are only
// read (Web Data from a copy).
namespace koan::importer {

// The source's default search engine: Preferences'
// default_search_provider_data, else its Web Data keywords row named by
// default_search_provider.guid.
struct DefaultSearchEngine {
  std::u16string short_name;
  std::u16string keyword;
  // http(s), with {searchTerms}; or a prepopulated engine's own template.
  std::string url;
  std::string suggestions_url;
  std::string favicon_url;
  // One of Chromium's prepopulated engines (> 0), or the user's own (0).
  int prepopulate_id = 0;
};

// A site exception of profile.content_settings.exceptions, as Chromium
// stores it: the setting's pref name ("media_stream_camera"), the pattern
// pair and the ContentSetting value. Only lasting ones: none that expires
// (a one-time or temporary grant) or ends with the session.
struct SiteException {
  std::string type;
  std::string primary_pattern;
  std::string secondary_pattern;
  int setting = 0;
};

// A host's zoom level (the default partition's).
struct HostZoomLevel {
  std::string host;
  double level = 0;
};

// What a Preferences file holds that the import brings. Unset: the source
// keeps its default there (Chromium writes only what the user changed).
struct PreferencesSettings {
  std::optional<DefaultSearchEngine> default_search;
  // default_search_provider.guid when there is no
  // default_search_provider_data: its keywords row in Web Data.
  std::string default_search_guid;
  std::vector<SiteException> site_exceptions;
  std::vector<HostZoomLevel> zoom_levels;
  std::optional<double> default_zoom_level;
  // An absolute path; ReadBrowserSettings() keeps it only if it exists here.
  std::optional<base::FilePath> download_directory;
  std::optional<bool> prompt_for_download;
  // "Continue where you left off" (1), or it and the startup_urls (6), which
  // is also what "Open specific pages" (4) becomes; never 4 or "New Tab
  // page" (5), which would turn off the session restore Koan keeps on by
  // default (as Zen) and its Spaces rely on.
  std::optional<int> restore_on_startup;
  std::vector<std::string> startup_urls;
  // The user's languages, in order (intl.selected_languages, else the
  // accept-languages derived from them): language tags only ("en-US,fr").
  std::optional<std::string> selected_languages;
  std::optional<bool> translate_enabled;
  std::vector<std::string> translate_blocked_languages;
};

// Parses a Preferences file's JSON. Malformed or unexpected values are left
// out one by one.
PreferencesSettings ParsePreferences(std::string_view json);

// The keywords row of `web_data_file` with sync_guid `guid`, as the default
// search engine; nullopt without one, or for a script or browser page URL.
std::optional<DefaultSearchEngine> ReadSearchEngineByGuid(
    const base::FilePath& web_data_file,
    std::string_view guid);

// A saved address (Web Data's addresses and address_type_tokens tables;
// local_addresses and local_addresses_type_tokens before Chromium 124): its
// values by Chromium's FieldType number, which is stable (it is what
// Chromium stores), with their verification status.
struct AddressToken {
  int type = 0;
  std::u16string value;
  int verification_status = 0;
};
struct ImportedAddress {
  std::string guid;
  std::string language_code;
  int use_count = 0;
  base::Time use_date;
  std::vector<AddressToken> tokens;
};
std::vector<ImportedAddress> ReadAddresses(const base::FilePath& web_data_file);

// A saved card (Web Data's credit_cards; the number decrypted as a saved
// password is). Its number is never logged. Its security code is not read.
struct ImportedCard {
  std::u16string number;
  std::u16string name_on_card;
  int expiration_month = 0;
  int expiration_year = 0;
  std::u16string nickname;
  int use_count = 0;
  base::Time use_date;
};
// A saved IBAN (local_ibans), decrypted the same way.
struct ImportedIban {
  std::u16string value;
  std::u16string nickname;
};
struct PaymentMethods {
  std::vector<ImportedCard> cards;
  std::vector<ImportedIban> ibans;
};
// The cards and IBANs of `web_data_file`. `keys` is called (it may ask the
// keychain) only if there is one; those that don't decrypt are left out.
PaymentMethods ReadPaymentMethods(
    const base::FilePath& web_data_file,
    base::FunctionRef<base::span<const PasswordKey>()> keys);

// Everything the settings item brings from one profile.
struct BrowserSettings {
  PreferencesSettings preferences;
  std::vector<ImportedAddress> addresses;
  PaymentMethods payment_methods;
};

// Reads `profile_dir`'s Preferences and Web Data. `keys` as for
// ReadPaymentMethods().
BrowserSettings ReadBrowserSettings(
    const base::FilePath& profile_dir,
    base::FunctionRef<base::span<const PasswordKey>()> keys);

// Adds `other` (a later profile's, for "All profiles") to `settings`: its
// exceptions, zoom levels, addresses and payment methods that `settings`
// lacks; its single values where `settings` has none.
void MergeBrowserSettings(BrowserSettings other, BrowserSettings& settings);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_SETTINGS_READER_H_
