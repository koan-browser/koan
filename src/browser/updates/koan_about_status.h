// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UPDATES_KOAN_ABOUT_STATUS_H_
#define KOAN_BROWSER_UPDATES_KOAN_ABOUT_STATUS_H_

#include <stdint.h>

#include <optional>
#include <string>

#include "base/time/time.h"
// The enum only: Koan's VersionUpdater (koan_version_updater.cc) is linked
// in its place, and this target must not link the About page's.
#include "chrome/browser/ui/webui/help/version_updater.h"  // nogncheck
#include "koan/browser/updates/koan_update_install_logic.h"
#include "koan/browser/updates/koan_update_logic.h"

// Settings > About Koan (chrome://settings/help) as a front end for Koan's
// updater (#684), as Zen's About dialog is for Zen's: what the page shows for
// where the updater stands. The updater's state is koan_updates.cc's; the
// page's VersionUpdater is koan_version_updater.cc.
//
// Pure, so the unit tests cover every state.
namespace koan::updates {

// Where an installer (the Mac's UpdateInstaller, the Flatpak's
// FlatpakInstaller) stands with the newest release.
struct InstallStatus {
  Stage stage = Stage::kIdle;
  // The release it works on (empty while idle).
  std::string version;
  // The download's (the Mac) or the portal's update's (the Flatpak) progress,
  // 0 to 100; -1 when it isn't known.
  int percent = -1;
  // With kManual: why Koan can't install it itself, when that is the reason
  // (nullopt: a download or a check of the release failed).
  std::optional<Blocker> blocker;
};

// Where Koan's updater stands.
struct AboutState {
  // This build's platform has releases (CurrentPlatform()).
  bool supported = false;
  // Settings' "Check for updates" (prefs::kUpdatesCheckEnabled).
  bool checks_enabled = true;
  // The manifest request is in flight.
  bool checking = false;
  // This launch's last request failed, or its manifest didn't verify.
  bool check_failed = false;
  // This build's Koan version, and the newest release whose manifest
  // verified (this launch's check, or the one kept from before; empty if
  // none).
  std::string running_version;
  std::string latest_version;
  // The installer's, where Koan installs releases itself.
  std::optional<InstallStatus> install;
  // An update is installed (the Flatpak) or staged (the Mac), waiting for a
  // restart.
  bool ready = false;
  // The channel followed (Settings' Update channel, #764), and the one this
  // build was made for (BuildChannel()).
  UpdateChannel channel = UpdateChannel::kRelease;
  UpdateChannel build_channel = UpdateChannel::kRelease;
  // The updater has a key for the channel (UpdateSource::public_key: the
  // nightly one may not be committed yet).
  bool channel_built_in = true;
  // The Linux Flatpak follows a channel other than the remote it was
  // installed from: the portal can't move it, the user runs
  // FlatpakChannelMoveCommand(channel).
  bool flatpak_move = false;
};

// What VersionUpdater's StatusCallback tells the page.
struct AboutStatus {
  VersionUpdater::Status status = VersionUpdater::DISABLED;
  // 0 to 100, only with UPDATING (the page CHECKs that).
  int progress = 0;
  // The release, when there is one.
  std::string version;
  // HTML for the status line, which the page sanitizes (text, and
  // <a href="https://…"> or "chrome://…"). Shown for the statuses without a
  // string of their own.
  std::u16string message;

  friend bool operator==(const AboutStatus&, const AboutStatus&) = default;
};

// The page shows FAILED_HTTP and FAILED_DOWNLOAD as their message alone: no
// icon, no throbber, and no "Learn more" link to Google's help (only FAILED
// has those; about_page.ts). Koan's plain sentences use them: about the check
// (turned off, failed), and about a release Koan doesn't install by itself.
inline constexpr VersionUpdater::Status kCheckNotice =
    VersionUpdater::FAILED_HTTP;
inline constexpr VersionUpdater::Status kReleaseNotice =
    VersionUpdater::FAILED_DOWNLOAD;

AboutStatus GetAboutStatus(const AboutState& state);

// Opening the About page checks now, with the timed check's request and
// rules (koan_updates.h), unless that would tell nothing new: no check is
// possible (also: no key for the channel), one is running, an update is
// downloading, staging or ready, or a check this launch succeeded less than
// kAboutCheckFreshness ago
// (`last_success`, null if none).
inline constexpr base::TimeDelta kAboutCheckFreshness = base::Minutes(10);
bool ShouldCheckForAbout(const AboutState& state,
                         base::Time last_success,
                         base::Time now);

// Settings > Look and Feel > Updates > Update channel (#764): the note under
// the menu for the channel chosen, and on Linux the command to run, if any.
struct ChannelNote {
  std::string text;
  // FlatpakChannelMoveCommand(): the Flatpak came from the other channel's
  // remote.
  std::string command;
};

// The note for `selected`, in a build made for `build_channel` that has the
// nightly key or not (`nightly_built_in`), on the Mac or in the Linux
// Flatpak.
ChannelNote GetChannelNote(UpdateChannel selected,
                           UpdateChannel build_channel,
                           bool nightly_built_in,
                           bool mac,
                           bool flatpak);

// `done` of `size` bytes, 0 to 100; -1 when `size` isn't known.
int DownloadPercent(int64_t done, int64_t size);

}  // namespace koan::updates

#endif  // KOAN_BROWSER_UPDATES_KOAN_ABOUT_STATUS_H_
