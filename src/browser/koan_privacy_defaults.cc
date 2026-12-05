// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_privacy_defaults.h"

#include "base/values.h"
#include "components/autofill/core/common/autofill_prefs.h"
#include "components/password_manager/core/common/password_manager_pref_names.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/safe_browsing/core/common/safe_browsing_prefs.h"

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
}

}  // namespace koan
