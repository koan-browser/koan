// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_PRIVACY_DEFAULTS_H_
#define KOAN_BROWSER_KOAN_PRIVACY_DEFAULTS_H_

class PrefRegistrySimple;

namespace koan {

// Koan's privacy defaults for a profile: Safe Browsing off, no saving of
// passwords, addresses, cards or form entries unless the user turns it on,
// Brave Search as the search engine, and about:blank instead of the new tab
// page. Defaults only: the user's own choice in Settings and enterprise policy
// still win. Decisions:
// .agents/notes/decisions/2026-12-05-safe-browsing-passwords-off.md
// .agents/notes/decisions/2026-12-06-owner-answers-shell-base.md
//
// Called at the end of the profile's RegisterProfilePrefs()
// (chrome/browser/profiles/pref_service_builder_utils.cc), after upstream and
// every keyed service have registered the prefs it changes.
void SetPrivacyPrefDefaults(PrefRegistrySimple* registry);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_PRIVACY_DEFAULTS_H_
