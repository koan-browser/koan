// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UPDATES_KOAN_UPDATE_HOOKS_H_
#define KOAN_BROWSER_UPDATES_KOAN_UPDATE_HOOKS_H_

// The declarations upstream's build includes (this header alone; the
// definitions are in koan_update_service.cc and link through
// //chrome/browser/ui/webui_browser:impl). Call sites:
//
// - chrome/browser/chrome_browser_main.cc: Start() once the browser is up.
// - chrome/browser/prefs/browser_prefs.cc: RegisterLocalStatePrefs() in
//   RegisterLocalState().
// - chrome/browser/ui/webui/settings/browser_lifetime_handler.cc:
//   RelaunchToUpdate() from HandleRelaunch().

class PrefRegistrySimple;

namespace content {
class WebContents;
}

namespace koan::updates {

// Starts the updater: finds out what the last install left (the marker) and
// confirms or rolls it back, and takes releases found from here on. The
// update check itself waits for the first normal shell window
// (OnShellReady(), koan_update_service.h).
void Start();

// Registers Koan's Local State prefs (koan_update_prefs.h) with their
// defaults.
void RegisterLocalStatePrefs(PrefRegistrySimple* registry);

// Settings' Relaunch (the About page's, once an update is ready). With an
// update installed (the Flatpak) or staged (the Mac), Koan's
// "Restart to update" in `web_contents`' window, so that the update is
// swapped in or the new version starts, and an agent using Koan is asked
// first; returns true. Otherwise false, for Chromium's own relaunch.
bool RelaunchToUpdate(content::WebContents* web_contents);

}  // namespace koan::updates

#endif  // KOAN_BROWSER_UPDATES_KOAN_UPDATE_HOOKS_H_
