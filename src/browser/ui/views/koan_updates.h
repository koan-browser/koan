// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_UPDATES_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_UPDATES_H_

#include "base/callback_list.h"
#include "base/functional/callback_forward.h"

class BrowserView;

// Updates from Koan's tagged GitHub releases (issues #84, #549;
// koan_update_logic.h). Browser-wide, started by the first normal window:
//
// - Zen's "Update Complete!" (ZenUpdates.mjs): after a launch of a build
//   other than the previous launch's (Koan's or Chromium's version), the
//   sidebar shows Zen's notification once, with what's new (the release
//   page of this version).
// - The update check: a minute after the first window, then at most every
//   12 hours (koan_prefs.h kUpdatesCheckEnabled, on by default), one request
//   for the latest release's signed manifest (koan_update_source.h). It
//   carries no cookies, no credentials and nothing about the user; Incognito
//   windows never start it. When the manifest's entry for this platform
//   verifies and its version is newer, the sidebar says so once for that
//   version, with what's new and the release to download (on Linux also the
//   Flatpak install command).
// - The update channel (#764; prefs::kUpdatesChannel): Releases, or Nightly,
//   which reads the newest nightly's manifest with the nightly key instead
//   (koan_update_source.h). A switch drops what the other channel found and
//   checks at once. Moving back to Releases never downgrades: only a newer
//   release is taken. A Linux Flatpak installed from the other channel's
//   remote can't be moved by the portal, so the notice, Settings and the
//   About page give the commands that move it (FlatpakChannelMoveCommand()).
// - On the Mac, Koan installs it itself (#550, koan_update_installer.h): the
//   release downloads in the background ("Update Available!" with Update
//   first, if the user chose to decide), and once it is staged the sidebar
//   says "Restart to update". Where Koan can't replace itself (a read-only
//   or translocated copy, a folder it can't write, a failed download or
//   check) the notice links the release page.
// - Koan's Linux Flatpak updates itself through Flatpak's portal (#638,
//   koan_flatpak_installer.h), from its Flatpak repository, once that serves
//   the commit the release's manifest signs; then "Restart to update" too.
//   Without that (no origin, outside a Flatpak) the notice links the release
//   page and copies the Flatpak install command.
// - Settings > About Koan (chrome://settings/help) shows the same state
//   (#684, koan_version_updater.cc), and opening it checks now, with the same
//   request and rules (ShouldCheckForAbout()).
namespace koan::updates {

struct AboutState;  // koan_about_status.h

// From KoanBrowserViewController, once `browser_view` is in its widget.
void OnBrowserWindowShown(BrowserView* browser_view);

// Whether an update is downloaded, checked and staged (the Mac) or installed
// (the Flatpak), waiting for Koan to restart.
bool IsUpdateReadyToInstall();

// "Restart to update" (the sidebar's notice, the app menu's "Relaunch to
// update", the menu bar's item): restarts Koan as Chromium's own relaunch
// does, so the session comes back, and the update is swapped in on the way
// (the Mac) or the new version starts (the Flatpak).
// While an agent is using Koan it asks first. `browser_view` (may be null) is
// the window to ask in.
void RestartToUpdate(BrowserView* browser_view);

// The About page (#684): where the updater stands.
AboutState GetAboutState();

// The About page was opened: the update check runs now, unless
// ShouldCheckForAbout() says it would tell nothing new. Nothing before the
// first normal window has started the updater.
void CheckForAbout();

// `callback` runs whenever GetAboutState() may have changed.
[[nodiscard]] base::CallbackListSubscription AddAboutObserver(
    base::RepeatingClosure callback);

}  // namespace koan::updates

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_UPDATES_H_
