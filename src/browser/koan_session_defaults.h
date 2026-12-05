// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_SESSION_DEFAULTS_H_
#define KOAN_BROWSER_KOAN_SESSION_DEFAULTS_H_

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

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SESSION_DEFAULTS_H_
