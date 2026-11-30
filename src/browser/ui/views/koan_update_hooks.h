// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_UPDATE_HOOKS_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_UPDATE_HOOKS_H_

namespace content {
class WebContents;
}

namespace koan::updates {

// Settings' Relaunch (the About page's "Relaunch" once an update is ready;
// browser_lifetime_handler.cc.patch, #684). With an update installed (the
// Flatpak) or staged (the Mac), Koan's "Restart to update"
// (RestartToUpdate(), koan_updates.h) in `web_contents`' window, so that the
// update is swapped in or the new version starts, and an agent using Koan is
// asked first; returns true. Otherwise false, for Chromium's relaunch.
bool RelaunchToUpdate(content::WebContents* web_contents);

}  // namespace koan::updates

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_UPDATE_HOOKS_H_
