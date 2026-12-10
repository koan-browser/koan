// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_SESSION_DEFAULTS_H_
#define KOAN_BROWSER_KOAN_SESSION_DEFAULTS_H_

class PrefRegistrySimple;

namespace koan {

// Koan keeps the user's tabs: a restart reopens them ("Continue where you left
// off" is the default On startup choice; the user can still change it), and
// after a crash the last session is restored without asking. Chromium instead
// opens a new tab page and, after a crash, asks with a bubble that the WebUI
// shell never shows, which left session saving paused for good.
// Decision: .agents/notes/decisions/2026-12-05-always-restore-tabs.md

// Read by SessionStartupPref::GetDefaultStartupType().
bool ContinueSessionByDefault();

// Read where Chromium would show the "Restore pages?" bubble after a crash.
bool RestoreAfterCrashWithoutAsking();

// Koan's Local State defaults. With several profiles, a start reopens the
// windows of every profile that was open at quit, each with its tabs, instead
// of showing Chromium's profile picker first: the picker's "Show on startup"
// is off by default. The user can tick it in the picker, and the
// BrowserProfilePickerAvailabilityOnStartup policy still wins.
// Decision: .agents/notes/decisions/2026-12-10-no-profile-picker-on-start.md
//
// Called at the end of RegisterLocalState()
// (chrome/browser/prefs/browser_prefs.cc), after every Local State pref is
// registered.
void SetLocalStatePrefDefaults(PrefRegistrySimple* registry);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SESSION_DEFAULTS_H_
