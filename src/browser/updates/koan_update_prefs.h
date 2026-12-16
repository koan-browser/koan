// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UPDATES_KOAN_UPDATE_PREFS_H_
#define KOAN_BROWSER_UPDATES_KOAN_UPDATE_PREFS_H_

// Koan's update prefs, all Local State (the application's, as Zen's
// zen.updates.* are): registered by RegisterLocalStatePrefs()
// (koan_update_hooks.h) from chrome/browser/prefs/browser_prefs.cc.

namespace koan::updates::prefs {

// Check the latest release's signed manifest at most every 6 hours
// (koan_update_logic.h). On by default; never from an Incognito window.
inline constexpr char kUpdatesCheckEnabled[] = "koan.updates.check_enabled";
// When the last check ran (whatever its outcome).
inline constexpr char kUpdatesLastCheck[] = "koan.updates.last_check";
// The last manifest that verified, as fetched: verified again before each
// use, so the notice can wait for a shell window (or for the check to be
// turned back on) across restarts.
inline constexpr char kUpdatesLatestManifest[] = "koan.updates.latest_manifest";
// The version "Update Available!" was last shown for (it shows once per
// version).
inline constexpr char kUpdatesNotifiedVersion[] =
    "koan.updates.notified_version";
// Also check and offer develop nightlies alongside releases. On by default:
// when false, Koan checks and offers tagged releases only.
inline constexpr char kUpdatesIncludeNightlies[] =
    "koan.updates.include_nightlies";
// The last nightly manifest that verified, as fetched: verified again before
// each use, with this build's nightly key.
inline constexpr char kUpdatesLatestNightlyManifest[] =
    "koan.updates.latest_nightly_manifest";
// The nightly version "Update Available!" was last shown for (once per
// version, tracked separately from releases).
inline constexpr char kUpdatesNotifiedNightlyVersion[] =
    "koan.updates.notified_nightly_version";
// Zen's zen.updates.show-update-notification (default on): the shell's
// "Update Complete!" after a launch of a build other than the last launch's.
inline constexpr char kUpdatesShowUpdateNotification[] =
    "koan.updates.show_update_notification";
// The build of the last launch (Zen's zen.updates.last-version and
// last-build-id): Koan's and Chromium's versions, BuildStamp().
inline constexpr char kUpdatesLastBuild[] = "koan.updates.last_build";
// Firefox's app.update.auto, where Koan installs releases itself (the Mac,
// the Flatpak): true (the default) is "Automatically download and install
// updates", false is "Check for updates, but let me choose to install them"
// (nothing downloads until the user clicks Update).
inline constexpr char kUpdatesAutoInstall[] = "koan.updates.auto_install";
// A version that was rolled back or failed to install, and isn't installed
// automatically until held_until (null: for good), and how often it failed
// (InstallHold, koan_update_install_logic.h). The release page is offered
// for it instead.
inline constexpr char kUpdatesHeldVersion[] = "koan.updates.held_version";
inline constexpr char kUpdatesHeldUntil[] = "koan.updates.held_until";
inline constexpr char kUpdatesHeldCount[] = "koan.updates.held_count";

}  // namespace koan::updates::prefs

#endif  // KOAN_BROWSER_UPDATES_KOAN_UPDATE_PREFS_H_
