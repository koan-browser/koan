// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_command_ranking.h"

#include "components/prefs/pref_registry_simple.h"

namespace koan {

void RegisterCommandRankingPrefs(PrefRegistrySimple* registry) {
  registry->RegisterDictionaryPref(kCommandRankingPref);
}

}  // namespace koan
