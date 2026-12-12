// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_privacy_defaults.h"

#include <memory>

#include "base/time/time.h"
#include "base/values.h"
#include "chrome/common/pref_names.h"
#include "components/autofill/core/common/autofill_prefs.h"
#include "components/password_manager/core/common/password_manager_pref_names.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/safe_browsing/core/common/safe_browsing_prefs.h"
#include "components/search_engines/default_search_manager.h"
#include "components/search_engines/template_url_data.h"
#include "components/search_engines/template_url_data_util.h"
#include "third_party/search_engines_data/resources/definitions/prepopulated_engines.h"

namespace koan {

void SetPrivacyPrefDefaults(PrefRegistrySimple* registry) {
  // "No protection" in chrome://settings/security: no list updates or URL
  // checks sent to Google.
  registry->SetDefaultPrefValue(::prefs::kSafeBrowsingEnabled,
                                base::Value(false));
  // "Offer to save passwords".
  registry->SetDefaultPrefValue(
      password_manager::prefs::kCredentialsEnableService, base::Value(false));
  // "Save and fill addresses"; also gates single-field autocomplete
  // (autofill::prefs::IsAutocompleteEnabled()).
  registry->SetDefaultPrefValue(autofill::prefs::kAutofillProfileEnabled,
                                base::Value(false));
  // "Save and fill payment methods".
  registry->SetDefaultPrefValue(autofill::prefs::kAutofillCreditCardEnabled,
                                base::Value(false));

  // Brave Search, with its suggestions, as the default search engine: the
  // default of the pref that holds the user's pick, so picking another engine
  // in Settings wins and "Reset settings" comes back to Brave. Chromium's own
  // Brave entry (prepopulated id 109), so its URLs follow upstream's data.
  // Fixed dates: the dict must be the same at every start (DefaultSearchManager
  // mirrors it and compares).
  std::unique_ptr<TemplateURLData> brave =
      TemplateURLDataFromPrepopulatedEngine(TemplateURLPrepopulateData::brave);
  brave->date_created = base::Time();
  brave->last_modified = base::Time();
  registry->SetDefaultPrefValue(
      DefaultSearchManager::kDefaultSearchProviderDataPrefName,
      base::Value(TemplateURLDataToDictionary(*brave)));

  // No new tab page: chrome://newtab (a new window, the first start, any path
  // that still opens a tab) is about:blank, so nothing loads Google's page,
  // its doodle or the search engine's remote new tab page. Same rewrite as the
  // NewTabPageLocation policy; Incognito keeps its local page.
  registry->SetDefaultPrefValue(::prefs::kNewTabPageLocationOverride,
                                base::Value("about:blank"));
}

}  // namespace koan
