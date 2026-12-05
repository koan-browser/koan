// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_PRIVACY_DEFAULTS_H_
#define KOAN_BROWSER_KOAN_PRIVACY_DEFAULTS_H_

class PrefRegistrySimple;

namespace koan {

// Koan's privacy defaults for a profile: Safe Browsing off, and no saving of
// passwords, addresses, cards or form entries unless the user turns it on.
// Defaults only: the user's own choice in Settings and enterprise policy
// still win. Decision:
// .agents/notes/decisions/2026-12-05-safe-browsing-passwords-off.md
//
// Called at the end of chrome's RegisterProfilePrefs(), after upstream has
// registered every pref it changes.
void SetPrivacyPrefDefaults(PrefRegistrySimple* registry);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_PRIVACY_DEFAULTS_H_
