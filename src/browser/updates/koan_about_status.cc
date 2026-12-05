// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/updates/koan_about_status.h"

#include <algorithm>
#include <string_view>
#include <utility>

#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "koan/browser/updates/koan_update_logic.h"
#include "koan/common/koan_url_constants.h"
#include "url/gurl.h"

namespace koan::updates {

namespace {

std::u16string Html(std::string_view text) {
  return base::EscapeForHTML(base::UTF8ToUTF16(text));
}

// A link in the status line. https:// opens in a new tab; Koan's settings
// open in this one.
std::u16string Link(const GURL& url, std::u16string_view text) {
  const bool new_tab = url.SchemeIs(url::kHttpsScheme);
  return base::StrCat({u"<a href=\"", Html(url.spec()), u"\"",
                       new_tab ? u" target=\"_blank\"" : u"", u">", text,
                       u"</a>"});
}

// "its release page", linked: the release's, or the list of releases.
std::u16string ReleasePageLink(std::string_view version) {
  GURL url = ReleasePageUrl(version);
  if (!url.is_valid()) {
    url = GURL(kReleasesUrlPrefix);
  }
  return base::StrCat({u"its ", Link(url, u"release page")});
}

std::u16string ChecksOffMessage() {
  return base::StrCat(
      {u"Checking for updates is off. Turn on Check for "
       u"updates in ",
       Link(GURL(koan::kSettingsURL), u"Look and Feel"),
       u" to get new versions of Koan."});
}

std::u16string CheckFailedMessage() {
  return u"Koan couldn't check for updates. Check your internet connection, "
         u"then open this page again.";
}

// "Koan 0.0.4", "Koan Nightly 2026-12-05 01:23 UTC" (VersionDisplayName()),
// for HTML.
std::u16string Name(std::string_view version) {
  return base::EscapeForHTML(VersionDisplayName(version));
}

std::u16string ChannelLabel(UpdateChannel channel) {
  return channel == UpdateChannel::kNightly ? u"Nightly" : u"Releases";
}

// Settings, where the update channel is chosen.
std::u16string SettingsLink() {
  return Link(GURL(koan::kSettingsURL), u"Look and Feel");
}

// Why Koan can't install `version` itself, and where to get it instead.
std::u16string ManualMessage(std::string_view version,
                             std::optional<Blocker> blocker) {
  const std::u16string koan_version = Name(version);
  const std::u16string download =
      base::StrCat({u"download it from ", ReleasePageLink(version), u"."});
  if (!blocker) {
    // Failed downloads, or a copy that didn't check out.
    return base::StrCat({u"Koan couldn't download or verify ", koan_version,
                         u". You can ", download});
  }
  switch (*blocker) {
    case Blocker::kTranslocated:
      return base::StrCat(
          {koan_version,
           u" is out, but macOS runs this copy of Koan from a read-only "
           u"place, so Koan can't update it. Move Koan to your Applications "
           u"folder, or ",
           download});
    case Blocker::kReadOnly:
      return base::StrCat({koan_version,
                           u" is out, but this copy of Koan is on a read-only "
                           u"disk, so Koan can't update it. You can ",
                           download});
    case Blocker::kNotWritable:
      return base::StrCat({koan_version,
                           u" is out, but Koan can't write to the folder it's "
                           u"in, so it can't update itself. You can ",
                           download});
    case Blocker::kNoRenameSwap:
      return base::StrCat(
          {koan_version,
           u" is out, but the disk Koan is on can't swap in a new version, so "
           u"Koan can't update itself. Move Koan to your Applications folder, "
           u"or ",
           download});
    case Blocker::kHeld:
      return base::StrCat({koan_version,
                           u" didn't install correctly before, so Koan won't "
                           u"try it again by itself. You can ",
                           download});
    case Blocker::kUnsupported:
    case Blocker::kNoFile:
      return base::StrCat({koan_version,
                           u" is out, but Koan can't install it here by "
                           u"itself. You can ",
                           download});
  }
}

AboutStatus ReleaseNotice(std::string version, std::u16string message) {
  AboutStatus result;
  result.status = kReleaseNotice;
  result.version = std::move(version);
  result.message = std::move(message);
  return result;
}

AboutStatus CheckNotice(std::u16string message) {
  AboutStatus result;
  result.status = kCheckNotice;
  result.message = std::move(message);
  return result;
}

// Moving to Releases never goes back to an older version (Chromium's
// profiles don't), so a nightly waits for the next release.
std::u16string NoDowngradeMessage(std::string_view latest_release) {
  std::u16string latest;
  if (!latest_release.empty()) {
    latest = base::StrCat({u" (the latest is ", Name(latest_release), u")"});
  }
  return base::StrCat(
      {u"Koan follows the Releases channel. This nightly is newer than the "
       u"latest release",
       latest,
       u", and Koan never goes back to an older version: you'll get the next "
       u"release newer than this build."});
}

// The Linux Flatpak was installed from the other channel's remote.
AboutStatus FlatpakMoveNotice(const AboutState& state) {
  // Monospace, so "--user" doesn't read as a dash (the page's sanitizer
  // keeps <kbd>).
  const std::u16string command = base::StrCat(
      {u"<kbd>", Html(FlatpakChannelMoveCommand(state.channel)), u"</kbd>"});
  const bool newer =
      !state.latest_version.empty() &&
      IsNewerVersion(state.latest_version, state.running_version);
  if (state.channel == UpdateChannel::kRelease) {
    // Flatpak refuses an older commit, so the command is safe at any time;
    // it only works once a newer release is out.
    if (newer) {
      return ReleaseNotice(
          state.latest_version,
          base::StrCat({Name(state.latest_version),
                        u" is out. This Koan came from the nightly "
                        u"repository, so it can't move to releases by "
                        u"itself. To move it, keeping your profile, run in "
                        u"a terminal: ",
                        command}));
    }
    return CheckNotice(base::StrCat(
        {NoDowngradeMessage(state.latest_version),
         u" This Koan came from the nightly repository: once that release is "
         u"out, run in a terminal: ",
         command}));
  }
  const std::u16string intro =
      newer ? base::StrCat({Name(state.latest_version), u" is out. "})
            : std::u16string();
  AboutStatus result = CheckNotice(base::StrCat(
      {intro,
       u"This Koan came from the releases repository, so it can't move to "
       u"nightlies by itself. To move it, keeping your profile, run in a "
       u"terminal: ",
       command}));
  if (newer) {
    result.status = kReleaseNotice;
    result.version = state.latest_version;
  }
  return result;
}

}  // namespace

AboutStatus GetAboutStatus(const AboutState& state) {
  AboutStatus result;
  if (!state.supported) {
    // No releases for this platform: nothing to check (the page hides the
    // status line).
    return result;
  }
  const InstallStatus* install = state.install ? &*state.install : nullptr;
  const std::string& install_version = install && !install->version.empty()
                                           ? install->version
                                           : state.latest_version;
  // Before "Check for updates": a staged update still installs when Koan
  // restarts, as Firefox's does.
  if (state.ready) {
    result.status = VersionUpdater::NEARLY_UPDATED;
    result.version = install_version;
    return result;
  }
  if (!state.checks_enabled) {
    result.status = kCheckNotice;
    result.message = ChecksOffMessage();
    return result;
  }
  if (!state.channel_built_in) {
    // The nightly key isn't committed yet (docs/RELEASING.md, "Nightlies").
    return CheckNotice(base::StrCat(
        {u"This build of Koan can't check for nightlies yet. To get new "
         u"versions, choose Releases as the update channel in ",
         SettingsLink(), u"."}));
  }
  if (install) {
    switch (install->stage) {
      case Stage::kDownloading:
        result.status = VersionUpdater::UPDATING;
        result.progress = std::clamp(install->percent, 0, 100);
        result.version = install_version;
        return result;
      case Stage::kPreparing:
        result.status = VersionUpdater::UPDATING;
        result.version = install_version;
        return result;
      case Stage::kWaitingForUser:
        // "Check for updates, but let me choose": the sidebar's "Update
        // Available!" has Update.
        return ReleaseNotice(
            install_version,
            base::StrCat({Name(install_version),
                          u" is out. Choose Update in the sidebar's notice to "
                          u"install it, or download it from ",
                          ReleasePageLink(install_version), u"."}));
      case Stage::kManual:
        return ReleaseNotice(install_version,
                             ManualMessage(install_version, install->blocker));
      case Stage::kIdle:
      case Stage::kReady:
        break;
    }
  }
  if (state.flatpak_move) {
    return FlatpakMoveNotice(state);
  }
  if (state.checking) {
    result.status = VersionUpdater::CHECKING;
    return result;
  }
  if (!state.latest_version.empty() &&
      IsNewerVersion(state.latest_version, state.running_version)) {
    const std::u16string koan_version = Name(state.latest_version);
    if (install) {
      // Found, not taken yet: the Flatpak waits for its repository to serve
      // the release.
      return ReleaseNotice(
          state.latest_version,
          base::StrCat({koan_version,
                        u" is out. Koan will install it in the background."}));
    }
    // Koan only tells about releases here.
    return ReleaseNotice(
        state.latest_version,
        base::StrCat({koan_version,
                      u" is out. Download it "
                      u"from ",
                      ReleasePageLink(state.latest_version), u"."}));
  }
  if (state.check_failed) {
    result.status = kCheckNotice;
    result.message = CheckFailedMessage();
    return result;
  }
  // A nightly on the Releases channel: nothing until a newer release.
  if (state.channel == UpdateChannel::kRelease &&
      IsNightlyVersion(state.running_version)) {
    return CheckNotice(NoDowngradeMessage(state.latest_version));
  }
  if (!state.latest_version.empty()) {
    if (state.channel == UpdateChannel::kNightly) {
      // Says which channel (the page's own "up to date" doesn't).
      return CheckNotice(
          base::StrCat({u"Koan is up to date on the ",
                        ChannelLabel(state.channel), u" channel."}));
    }
    result.status = VersionUpdater::UPDATED;
    return result;
  }
  // Nothing known yet, and no check running: say nothing.
  return result;
}

bool ShouldCheckForAbout(const AboutState& state,
                         base::Time last_success,
                         base::Time now) {
  if (!state.supported || !state.checks_enabled || !state.channel_built_in ||
      state.checking || state.ready) {
    return false;
  }
  // One release at a time (InstallFlow): a check finds nothing the
  // installer would take.
  if (state.install && (state.install->stage == Stage::kDownloading ||
                        state.install->stage == Stage::kPreparing)) {
    return false;
  }
  return last_success.is_null() || now < last_success ||
         now - last_success >= kAboutCheckFreshness;
}

ChannelNote GetChannelNote(UpdateChannel selected,
                           UpdateChannel build_channel,
                           bool nightly_built_in,
                           bool mac,
                           bool flatpak) {
  ChannelNote note;
  const bool nightly = selected == UpdateChannel::kNightly;
  if (nightly && !nightly_built_in) {
    note.text =
        "This build of Koan can't check for nightlies yet, so it won't update "
        "while Nightly is chosen.";
    return note;
  }
  if (nightly) {
    note.text =
        "A new build every night, with the newest changes. Nightlies are "
        "tested less than releases.";
  } else if (build_channel == UpdateChannel::kNightly) {
    note.text =
        "Koan never goes back to an older version: you'll get the next "
        "release newer than this build.";
  }
  if (selected == build_channel) {
    return note;
  }
  if (flatpak) {
    note.text += nightly
                     ? " This Koan came from the releases repository. To move "
                       "it to nightlies, keeping your profile, run this in a "
                       "terminal:"
                     : " This Koan came from the nightly repository. Once "
                       "that release is out, move it, keeping your profile, "
                       "by running this in a terminal:";
    note.command = FlatpakChannelMoveCommand(selected);
  } else if (mac) {
    // A nightly is signed with another certificate than a release, so the
    // keychain asks before the new copy reads Koan's item.
    note.text +=
        " After the switch, macOS may ask once for your login password, so "
        "that Koan can keep reading its saved data.";
  }
  return note;
}

int DownloadPercent(int64_t done, int64_t size) {
  if (size <= 0 || done < 0) {
    return -1;
  }
  return static_cast<int>(std::clamp<int64_t>(done * 100 / size, 0, 100));
}

}  // namespace koan::updates
