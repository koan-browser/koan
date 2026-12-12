// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_session_defaults.h"

#include "base/values.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_registry_simple.h"

namespace koan {

bool ContinueSessionByDefault() {
  return true;
}

bool RestoreAfterCrashWithoutAsking() {
  return true;
}

void SetLocalStatePrefDefaults(PrefRegistrySimple* registry) {
  // "Show on startup" in chrome://profile-picker. Read by
  // ProfilePicker::GetStartupMode(); with it off, the start opens the
  // profiles in prefs::kProfilesLastActive, each restoring its session.
  registry->SetDefaultPrefValue(prefs::kBrowserShowProfilePickerOnStartup,
                                base::Value(false));
}

}  // namespace koan
