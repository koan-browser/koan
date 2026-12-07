// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_HOST_PREFS_H_
#define KOAN_BROWSER_KOAN_HOST_PREFS_H_

class PrefService;

namespace content {
class BrowserContext;
}

// Koan's own settings (koan_prefs.h's) are the host profile's (#759,
// .agent/notes/upstream/real-profiles.md "Per-profile settings"). With
// features::kKoanRealProfiles, a tab, renderer or page of one of Koan's
// profiles reads them from Default's prefs, which Settings shows and edits;
// that profile's own copy holds only its defaults. Every other profile
// (Default, an incognito profile, a profile Koan doesn't list) reads its
// own, and with the flag off nothing changes.
namespace koan {

// The prefs Koan's settings for `context` are read from and written to.
PrefService& KoanPrefsOf(content::BrowserContext* context);
// The same for a profile whose prefs are `prefs`.
const PrefService& KoanPrefsFor(const PrefService& prefs);

// Set at startup by koan/browser/profiles/koan_real_profiles.cc: the host's
// prefs when `prefs` are one of Koan's profiles', else null. (A function
// pointer, so this target needs nothing of ProfileManager.)
using HostPrefsSource = PrefService* (*)(const PrefService& prefs);
void SetHostPrefsSource(HostPrefsSource source);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_HOST_PREFS_H_
