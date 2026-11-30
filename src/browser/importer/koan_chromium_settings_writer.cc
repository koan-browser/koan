// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_chromium_settings_writer.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>

#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "chrome/browser/autofill/personal_data_manager_factory.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/ui/zoom/chrome_zoom_level_prefs.h"
#include "chrome/common/pref_names.h"
#include "components/autofill/core/browser/country_type.h"
#include "components/autofill/core/browser/data_manager/addresses/address_data_manager.h"
#include "components/autofill/core/browser/data_manager/payments/payments_data_manager.h"
#include "components/autofill/core/browser/data_manager/personal_data_manager.h"
#include "components/autofill/core/browser/data_model/addresses/autofill_profile.h"
#include "components/autofill/core/browser/data_model/addresses/autofill_profile_comparator.h"
#include "components/autofill/core/browser/data_model/addresses/autofill_structured_address_component.h"
#include "components/autofill/core/browser/data_model/payments/credit_card.h"
#include "components/autofill/core/browser/data_model/payments/iban.h"
#include "components/autofill/core/browser/field_types.h"
#include "components/content_settings/core/browser/content_settings_info.h"
#include "components/content_settings/core/browser/content_settings_registry.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/browser/website_settings_info.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_pattern.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/language/core/browser/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/default_search_manager.h"
#include "components/search_engines/search_engines_pref_names.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_data.h"
#include "components/search_engines/template_url_service.h"
#include "components/translate/core/browser/translate_pref_names.h"
#include "content/public/browser/host_zoom_map.h"
#include "koan/browser/importer/koan_chromium_settings_reader.h"
#include "url/gurl.h"

namespace koan::importer {

namespace {

// The names koan_chromium_settings_reader.cc reads (it can't depend on
// these components): a rename upstream fails here.
static_assert(std::string_view(
                  DefaultSearchManager::kDefaultSearchProviderDataPrefName) ==
              "default_search_provider_data.template_url_data");
static_assert(std::string_view(::prefs::kDefaultSearchProviderGUID) ==
              "default_search_provider.guid");
static_assert(std::string_view(::language::prefs::kSelectedLanguages) ==
              "intl.selected_languages");
static_assert(std::string_view(::language::prefs::kAcceptLanguages) ==
              "intl.accept_languages");
static_assert(std::string_view(::translate::prefs::kOfferTranslateEnabled) ==
              "translate.enabled");
static_assert(std::string_view(::translate::prefs::kBlockedLanguages) ==
              "translate_blocked_languages");
static_assert(SessionStartupPref::kPrefValueLast == 1 &&
              SessionStartupPref::kPrefValueURLs == 4 &&
              SessionStartupPref::kPrefValueLastAndURLs == 6);

// Where Chromium keeps a profile's site exceptions, before each type's
// name (WebsiteSettingsInfo's pref_name()).
constexpr std::string_view kExceptionsPrefix =
    "profile.content_settings.exceptions.";

// The site exceptions the import brings: what the user decides per site in
// Chromium's Site settings. Not the browser's own records (permission
// embargo, site engagement, client hints...), which are website settings,
// not content settings, nor types a site gets only for a while (storage
// access grants). Types Koan doesn't have on this platform are left out by
// the registry.
constexpr ContentSettingsType kSiteExceptionTypes[] = {
    ContentSettingsType::COOKIES,
    ContentSettingsType::IMAGES,
    ContentSettingsType::JAVASCRIPT,
    ContentSettingsType::JAVASCRIPT_OPTIMIZER,
    ContentSettingsType::POPUPS,
    ContentSettingsType::GEOLOCATION,
    ContentSettingsType::NOTIFICATIONS,
    ContentSettingsType::MEDIASTREAM_MIC,
    ContentSettingsType::MEDIASTREAM_CAMERA,
    ContentSettingsType::CAMERA_PAN_TILT_ZOOM,
    ContentSettingsType::AUTOMATIC_DOWNLOADS,
    ContentSettingsType::MIDI_SYSEX,
    ContentSettingsType::BACKGROUND_SYNC,
    ContentSettingsType::SOUND,
    ContentSettingsType::ADS,
    ContentSettingsType::MIXEDSCRIPT,
    ContentSettingsType::PROTOCOL_HANDLERS,
    ContentSettingsType::SENSORS,
    ContentSettingsType::CLIPBOARD_READ_WRITE,
    ContentSettingsType::PAYMENT_HANDLER,
    ContentSettingsType::USB_GUARD,
    ContentSettingsType::SERIAL_GUARD,
    ContentSettingsType::HID_GUARD,
    ContentSettingsType::BLUETOOTH_GUARD,
    ContentSettingsType::BLUETOOTH_SCANNING,
    ContentSettingsType::FILE_SYSTEM_WRITE_GUARD,
    ContentSettingsType::VR,
    ContentSettingsType::AR,
    ContentSettingsType::IDLE_DETECTION,
    ContentSettingsType::WINDOW_MANAGEMENT,
    ContentSettingsType::LOCAL_FONTS,
    ContentSettingsType::AUTO_PICTURE_IN_PICTURE,
    ContentSettingsType::FEDERATED_IDENTITY_API,
    ContentSettingsType::KEYBOARD_LOCK,
    ContentSettingsType::POINTER_LOCK,
    ContentSettingsType::LOCAL_NETWORK_ACCESS,
};

// Whether `name` (a policy may set it) can be set.
bool CanSet(const PrefService& prefs, const char* name) {
  return prefs.IsUserModifiablePreference(name);
}

void SetDefaultSearch(Profile* profile, const DefaultSearchEngine& engine) {
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(profile);
  if (!service || service->is_default_search_managed()) {
    return;
  }
  if (!service->loaded()) {
    LOG(WARNING) << "Koan import: search engines not loaded; default search "
                    "engine not imported";
    return;
  }
  TemplateURL* match = nullptr;
  if (engine.prepopulate_id > 0) {
    for (TemplateURL* url : service->GetTemplateURLs()) {
      if (url->prepopulate_id() == engine.prepopulate_id) {
        match = url;
        break;
      }
    }
  }
  if (!match) {
    TemplateURL* same_keyword =
        service->GetTemplateURLForKeyword(engine.keyword);
    if (same_keyword && same_keyword->url() == engine.url) {
      match = same_keyword;
    }
  }
  if (!match) {
    const GURL url(engine.url);
    if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
      // A prepopulated engine Koan doesn't have.
      return;
    }
    TemplateURLData data;
    data.SetShortName(engine.short_name.empty() ? engine.keyword
                                                : engine.short_name);
    data.SetKeyword(engine.keyword);
    data.SetURL(engine.url);
    if (GURL(engine.suggestions_url).SchemeIsHTTPOrHTTPS()) {
      data.suggestions_url = engine.suggestions_url;
    }
    const GURL favicon(engine.favicon_url);
    if (favicon.SchemeIsHTTPOrHTTPS()) {
      data.favicon_url = favicon;
    }
    data.safe_for_autoreplace = false;
    match = service->Add(std::make_unique<TemplateURL>(data));
  }
  if (match && service->CanMakeDefault(match)) {
    service->SetUserSelectedDefaultSearchProvider(match);
  }
}

size_t SetSiteExceptions(Profile* profile,
                         const std::vector<SiteException>& exceptions) {
  HostContentSettingsMap* map =
      HostContentSettingsMapFactory::GetForProfile(profile);
  if (!map) {
    return 0;
  }
  size_t count = 0;
  for (const ContentSettingsType type : kSiteExceptionTypes) {
    const content_settings::ContentSettingsInfo* info =
        content_settings::ContentSettingsRegistry::GetInstance()->Get(type);
    if (!info) {
      continue;
    }
    const content_settings::WebsiteSettingsInfo* website_info =
        info->website_settings_info();
    // The patterns Koan already has a rule for (the user's, a policy's).
    std::set<std::pair<std::string, std::string>> existing;
    for (const ContentSettingPatternSource& rule :
         map->GetSettingsForOneType(type)) {
      existing.emplace(rule.primary_pattern.ToString(),
                       rule.secondary_pattern.ToString());
    }
    for (const SiteException& exception : exceptions) {
      if (base::StrCat({kExceptionsPrefix, exception.type}) !=
              website_info->pref_name() ||
          exception.setting <= CONTENT_SETTING_DEFAULT ||
          exception.setting >= CONTENT_SETTING_NUM_SETTINGS) {
        continue;
      }
      const auto setting = static_cast<ContentSetting>(exception.setting);
      const ContentSettingsPattern primary =
          ContentSettingsPattern::FromString(exception.primary_pattern);
      const ContentSettingsPattern secondary =
          ContentSettingsPattern::FromString(exception.secondary_pattern);
      // Not the type's default (both patterns "*", which the pref provider
      // refuses), not a pattern pair the type can't have
      // (HostContentSettingsMap CHECKs it). A primary "*" with a site is
      // fine: third-party cookies allowed or blocked on that site.
      if (!info->IsSettingValid(setting) || !primary.IsValid() ||
          !secondary.IsValid() ||
          (primary == ContentSettingsPattern::Wildcard() &&
           secondary == ContentSettingsPattern::Wildcard()) ||
          (secondary != ContentSettingsPattern::Wildcard() &&
           !website_info->SupportsSecondaryPattern()) ||
          !existing.emplace(primary.ToString(), secondary.ToString()).second) {
        continue;
      }
      map->SetContentSettingCustomScope(primary, secondary, type, setting);
      ++count;
    }
  }
  return count;
}

void SetZoomLevels(Profile* profile, const PreferencesSettings& settings) {
  if (settings.default_zoom_level) {
    if (ChromeZoomLevelPrefs* zoom_prefs = profile->GetZoomLevelPrefs()) {
      zoom_prefs->SetDefaultZoomLevelPref(*settings.default_zoom_level);
    }
  }
  content::HostZoomMap* map =
      content::HostZoomMap::GetDefaultForBrowserContext(profile);
  if (!map) {
    return;
  }
  std::set<std::string> existing;
  for (const content::HostZoomMap::ZoomLevelChange& level :
       map->GetAllZoomLevels()) {
    if (level.mode == content::HostZoomMap::ZOOM_CHANGED_FOR_HOST) {
      existing.insert(level.host);
    }
  }
  for (const HostZoomLevel& level : settings.zoom_levels) {
    if (!existing.contains(level.host)) {
      map->SetZoomLevelForHost(level.host, level.level);
    }
  }
}

void SetPrefs(PrefService& prefs, const PreferencesSettings& settings) {
  if (settings.download_directory &&
      CanSet(prefs, ::prefs::kDownloadDefaultDirectory)) {
    prefs.SetFilePath(::prefs::kDownloadDefaultDirectory,
                      *settings.download_directory);
    if (CanSet(prefs, ::prefs::kSaveFileDefaultDirectory)) {
      prefs.SetFilePath(::prefs::kSaveFileDefaultDirectory,
                        *settings.download_directory);
    }
  }
  if (settings.prompt_for_download &&
      CanSet(prefs, ::prefs::kPromptForDownload)) {
    prefs.SetBoolean(::prefs::kPromptForDownload,
                     *settings.prompt_for_download);
  }
  if (settings.restore_on_startup &&
      CanSet(prefs, ::prefs::kRestoreOnStartup) &&
      CanSet(prefs, ::prefs::kURLsToRestoreOnStartup)) {
    prefs.SetInteger(::prefs::kRestoreOnStartup, *settings.restore_on_startup);
    if (!settings.startup_urls.empty()) {
      base::ListValue urls;
      for (const std::string& url : settings.startup_urls) {
        urls.Append(url);
      }
      prefs.SetList(::prefs::kURLsToRestoreOnStartup, std::move(urls));
    }
  }
  // Chromium derives accept-languages from this list (LanguagePrefs).
  if (settings.selected_languages &&
      CanSet(prefs, ::language::prefs::kSelectedLanguages)) {
    prefs.SetString(::language::prefs::kSelectedLanguages,
                    *settings.selected_languages);
  }
  if (settings.translate_enabled &&
      CanSet(prefs, ::translate::prefs::kOfferTranslateEnabled)) {
    prefs.SetBoolean(::translate::prefs::kOfferTranslateEnabled,
                     *settings.translate_enabled);
  }
  if (!settings.translate_blocked_languages.empty() &&
      CanSet(prefs, ::translate::prefs::kBlockedLanguages)) {
    base::ListValue languages;
    for (const std::string& language : settings.translate_blocked_languages) {
      languages.Append(language);
    }
    prefs.SetList(::translate::prefs::kBlockedLanguages, std::move(languages));
  }
}

autofill::VerificationStatus VerificationStatusOf(int status) {
  return status >= 0 && status <= static_cast<int>(
                                      autofill::VerificationStatus::kMaxValue)
             ? static_cast<autofill::VerificationStatus>(status)
             : autofill::VerificationStatus::kNoStatus;
}

size_t AddAddresses(autofill::AddressDataManager& addresses,
                    const std::vector<ImportedAddress>& imported) {
  const autofill::AutofillProfileComparator comparator(
      g_browser_process->GetApplicationLocale());
  size_t count = 0;
  for (const ImportedAddress& address : imported) {
    const auto country = std::ranges::find(
        address.tokens, static_cast<int>(autofill::ADDRESS_HOME_COUNTRY),
        &AddressToken::type);
    autofill::AutofillProfile profile(
        autofill::AutofillProfile::RecordType::kLocalOrSyncable,
        autofill::AddressCountryCode(country == address.tokens.end()
                                         ? std::string()
                                         : base::UTF16ToUTF8(country->value)));
    for (const AddressToken& token : address.tokens) {
      const std::optional<autofill::FieldType> type =
          autofill::ToSafeFieldType(token.type);
      if (type &&
          autofill::AutofillProfile::kDatabaseStoredTypes.contains(*type)) {
        profile.SetRawInfoWithVerificationStatus(
            *type, token.value,
            VerificationStatusOf(token.verification_status));
      }
    }
    profile.set_language_code(address.language_code);
    profile.usage_history().set_use_count(
        static_cast<size_t>(std::max(address.use_count, 0)));
    if (!address.use_date.is_null()) {
      profile.usage_history().set_use_date(address.use_date);
    }
    profile.FinalizeAfterImport();
    if (std::ranges::any_of(addresses.GetProfiles(),
                            [&](const autofill::AutofillProfile* existing) {
                              return profile.IsSubsetOf(comparator, *existing);
                            })) {
      continue;
    }
    addresses.AddProfile(profile);
    ++count;
  }
  return count;
}

size_t AddPaymentMethods(autofill::PaymentsDataManager& payments,
                         const PaymentMethods& imported) {
  size_t count = 0;
  for (const ImportedCard& imported_card : imported.cards) {
    autofill::CreditCard card;
    card.SetNumber(imported_card.number);
    card.SetRawInfo(autofill::CREDIT_CARD_NAME_FULL,
                    imported_card.name_on_card);
    card.SetExpirationMonth(imported_card.expiration_month);
    card.SetExpirationYear(imported_card.expiration_year);
    if (!imported_card.nickname.empty()) {
      card.SetNickname(imported_card.nickname);
    }
    card.usage_history().set_use_count(
        static_cast<size_t>(std::max(imported_card.use_count, 0)));
    if (!imported_card.use_date.is_null()) {
      card.usage_history().set_use_date(imported_card.use_date);
    }
    if (std::ranges::any_of(payments.GetLocalCreditCards(),
                            [&](const autofill::CreditCard* existing) {
                              return existing->HasSameNumberAs(card);
                            })) {
      continue;
    }
    payments.AddCreditCard(card);
    ++count;
  }
  for (const ImportedIban& imported_iban : imported.ibans) {
    if (!autofill::Iban::IsValid(imported_iban.value) ||
        std::ranges::any_of(payments.GetLocalIbans(),
                            [&](const autofill::Iban* existing) {
                              return existing->value() == imported_iban.value;
                            })) {
      continue;
    }
    // AddAsLocalIban() gives it its guid and record type.
    autofill::Iban iban;
    iban.set_value(imported_iban.value);
    iban.set_nickname(imported_iban.nickname);
    if (!payments.AddAsLocalIban(std::move(iban)).empty()) {
      ++count;
    }
  }
  return count;
}

}  // namespace

void PrepareSettingsImport(Profile* profile) {
  if (TemplateURLService* service =
          TemplateURLServiceFactory::GetForProfile(profile)) {
    service->Load();
  }
}

void WriteBrowserSettings(Profile* profile, const BrowserSettings& settings) {
  const PreferencesSettings& prefs = settings.preferences;
  if (prefs.default_search) {
    SetDefaultSearch(profile, *prefs.default_search);
  }
  const size_t exceptions = SetSiteExceptions(profile, prefs.site_exceptions);
  SetZoomLevels(profile, prefs);
  SetPrefs(*profile->GetPrefs(), prefs);
  size_t addresses = 0;
  size_t payment_methods = 0;
  if (autofill::PersonalDataManager* data =
          autofill::PersonalDataManagerFactory::GetForBrowserContext(profile)) {
    addresses = AddAddresses(data->address_data_manager(), settings.addresses);
    payment_methods = AddPaymentMethods(data->payments_data_manager(),
                                        settings.payment_methods);
  }
  VLOG(1) << "Koan import: " << exceptions << " site exceptions, "
          << prefs.zoom_levels.size() << " zoom levels, " << addresses
          << " addresses, " << payment_methods << " cards and IBANs";
}

}  // namespace koan::importer
