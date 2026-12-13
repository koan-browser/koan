// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_sidebar_prefs.h"

#include "components/prefs/pref_registry_simple.h"

namespace koan {

void RegisterSidebarPrefs(PrefRegistrySimple* registry) {
  registry->RegisterBooleanPref(kSidebarOnRightPref, false);
  registry->RegisterIntegerPref(kSidebarWidthPref, 0);
}

}  // namespace koan
