// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UPDATES_KOAN_UPDATE_SERVICE_H_
#define KOAN_BROWSER_UPDATES_KOAN_UPDATE_SERVICE_H_

#include <string>
#include <string_view>

#include "base/callback_list.h"
#include "base/functional/callback_forward.h"
#include "base/values.h"
#include "koan/browser/updates/koan_update_logic.h"
#include "url/gurl.h"

class BrowserWindowInterface;
class Profile;

namespace content {
class WebContents;
}

namespace koan::updates {

struct AboutState;  // koan_about_status.h

// Updates from Koan's tagged GitHub releases (koan_update_logic.h), the
// Webium shell's updater. Browser-wide, one per process:
//
// - Started by ChromeBrowserMainParts (koan_update_hooks.h): it finds out
//   what the last install left (the marker) and confirms or rolls it back at
//   once, and takes releases found from here on. The update check itself
//   waits for the first normal shell window (OnShellReady()): a minute after
//   it, then at most every 6 hours (kCheckInterval), one request for the
//   latest release's signed manifest (koan_update_source.h). It carries no
//   cookies, no credentials and nothing about the user; Incognito windows
//   never start it and never see a notice.
// - Zen's "Update Complete!": after a launch of a build other than the
//   previous launch's (Koan's or Chromium's version, BuildStamp()), the
//   first normal shell window says so once, with what's new (the release
//   page of this version), until dismissed or superseded by a newer update.
// - When the manifest's entry for this platform verifies and its version is
//   newer, the shell's "koan-update" state says so (kind "available"): what's
//   new and the release to download (on Linux also the Flatpak install
//   command). On the Mac and in the Linux Flatpak Koan installs it itself
//   (koan_update_installer.h, koan_flatpak_installer.h): with updates
//   automatic (kUpdatesAutoInstall, the default) it downloads and stages in
//   the background ("downloading", then "preparing", then "ready"); with
//   "let me choose" the state waits for the shell's "install".
// - "Update & Restart" (the shell's action on "ready", or on "available"
//   with canInstall) restarts Koan as Chromium's own relaunch does, so the
//   session comes back, and the update is swapped in on the way (the Mac) or
//   the new version starts (the Flatpak). While an agent is using Koan it
//   asks first (agentActive; "restart-force" answers yes); another Koan
//   running from the same app asks to quit that one first (error).
// - Settings > About Koan (chrome://settings/help) shows the same state
//   (koan_version_updater.cc), and opening it checks now, with the same
//   request and rules (ShouldCheckForAbout()).

// What the shell's "koan-update" state says. The JSON the Lit shell reads
// (GetShellUpdateState()):
//
//   { kind: "none" | "available" | "downloading" | "preparing" | "ready" |
//           "updated",
//     channel: "release" | "nightly",
//     version: string, notesUrl: string, downloadUrl: string,
//     flatpakCommand: string, percent: -1..100, canInstall: bool,
//     agentActive: bool, error: string }
enum class ShellUpdateKind {
  // Nothing to say.
  kNone,
  // A newer release: what's new (notesUrl), how to get it (downloadUrl, or
  // canInstall to have Koan do it). On the Mac and in the Flatpak with "let
  // me choose", until "install".
  kAvailable,
  // Downloading (percent), on the way to "ready".
  kDownloading,
  // Staging and checking the copy (the Mac), or the portal updating the
  // Flatpak.
  kPreparing,
  // Staged or installed: "Update & Restart".
  kReady,
  // The build the user is on is new since the last launch (Zen's
  // "Update Complete!").
  kUpdated,
};

const char* ShellUpdateKindName(ShellUpdateKind kind);

// From the shell's ShellEventsHandler (koan_shell_events.cc), once a normal
// (non-Incognito) shell window is ready: starts the update check (the first
// a minute after it, then at most every 6 hours, kCheckInterval) and shows
// what there is (the "Update Complete!" of a new build, a release found
// before). Incognito windows never call it.
void OnShellReady();

// Where the updater stands, as the struct behind GetShellUpdateState().
struct ShellUpdateState {
  ShellUpdateKind kind = ShellUpdateKind::kNone;
  // Which stream the update (or, for "updated", the running build) is on.
  UpdateChannel channel = UpdateChannel::kRelease;
  // The release (or, for "updated", the running version) it is about.
  std::string version;
  // The release notes (verified: one of Koan's release pages), empty with
  // none.
  GURL notes_url;
  // The release page, where a release Koan can't install itself is got.
  GURL download_url;
  // Linux only: the command that installs the release's Flatpak once its
  // file is in the Downloads folder; empty without one.
  std::string flatpak_command;
  // "downloading" and "preparing": 0 to 100; -1 when it isn't known.
  int percent = -1;
  // Whether the shell's "install" / "Update & Restart" would do anything.
  bool can_install = false;
  // A restart is waiting for the user to say an agent may be interrupted
  // ("Restart anyway").
  bool agent_active = false;
  // Why nothing can happen ("Quit the other Koan first"), empty without a
  // reason.
  std::string error;
};

// The shell's state, the JSON above (every key always there). `profile` (may
// be null) supplies the Downloads folder for Linux's Flatpak fallback command.
base::DictValue GetShellUpdateState(Profile* profile = nullptr);

// A strictly validated action from the shell's "koanUpdateAction" [action]:
// "install" (download and install; restart once ready), "restart" (restart
// if ready, else like "install"), "restart-force" (restart, past the agent
// prompt), "dismiss" (the banner for now), "open-notes" (notesUrl in a new
// foreground tab), "open-download" (the release page, and on Linux the
// install command copied), "check" (check now, as the About page does).
// Anything else does nothing.
void RunShellAction(BrowserWindowInterface* browser, std::string_view action);

// The About page (chrome://settings/help, koan_version_updater.cc).
AboutState GetAboutState();
void CheckForAbout();

// Whether an update is downloaded, checked and staged (the Mac) or installed
// (the Flatpak), waiting for Koan to restart.
bool IsUpdateReadyToInstall();

// "Update & Restart" from a page (Settings' Relaunch; koan_update_hooks.h):
// Koan's own restart in `web_contents`' window, so the update is swapped in
// or the new version starts, and an agent using Koan is asked first. False
// when no update is ready, for Chromium's own relaunch.
bool RestartToUpdate(content::WebContents* web_contents);

// Runs `callback` whenever GetShellUpdateState() may have changed.
[[nodiscard]] base::CallbackListSubscription AddShellObserver(
    base::RepeatingClosure callback);

// Runs `callback` whenever GetAboutState() may have changed.
[[nodiscard]] base::CallbackListSubscription AddAboutObserver(
    base::RepeatingClosure callback);

}  // namespace koan::updates

#endif  // KOAN_BROWSER_UPDATES_KOAN_UPDATE_SERVICE_H_
