// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/updates/koan_about_status.h"

#include <optional>
#include <string>
#include <vector>

#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::updates {
namespace {

constexpr char kRunning[] = "0.0.3";
constexpr char kNewer[] = "0.0.4";
constexpr char16_t kReleaseLink[] =
    u"<a href=\"https://github.com/koan-browser/koan/releases/tag/v0.0.4\" "
    u"target=\"_blank\">release page</a>";

// Supported, checks on, the last check found this version.
AboutState UpToDate() {
  AboutState state;
  state.supported = true;
  state.running_version = kRunning;
  state.latest_version = kRunning;
  return state;
}

// As UpToDate(), with an installer (the Mac's or the Flatpak's) at `stage`
// with kNewer.
AboutState Installing(Stage stage,
                      int percent = -1,
                      std::optional<Blocker> blocker = std::nullopt) {
  AboutState state = UpToDate();
  state.latest_version = kNewer;
  InstallStatus install;
  install.stage = stage;
  install.version = stage == Stage::kIdle ? "" : kNewer;
  install.percent = percent;
  install.blocker = blocker;
  state.install = install;
  return state;
}

bool Contains(const std::u16string& text, std::u16string_view part) {
  return text.find(part) != std::u16string::npos;
}

TEST(KoanAboutStatusTest, UnsupportedPlatformHidesTheStatus) {
  AboutState state = UpToDate();
  state.supported = false;
  const AboutStatus status = GetAboutStatus(state);
  EXPECT_EQ(status.status, VersionUpdater::DISABLED);
  EXPECT_TRUE(status.message.empty());
  EXPECT_FALSE(ShouldCheckForAbout(state, base::Time(), base::Time::Now()));
}

TEST(KoanAboutStatusTest, UpToDate) {
  EXPECT_EQ(GetAboutStatus(UpToDate()).status, VersionUpdater::UPDATED);
  // A release older than this build (a nightly that is ahead) too.
  AboutState state = UpToDate();
  state.latest_version = "0.0.2";
  EXPECT_EQ(GetAboutStatus(state).status, VersionUpdater::UPDATED);
}

TEST(KoanAboutStatusTest, Checking) {
  AboutState state = UpToDate();
  state.latest_version.clear();
  state.checking = true;
  EXPECT_EQ(GetAboutStatus(state).status, VersionUpdater::CHECKING);
  // Also while one was known from before.
  state.latest_version = kRunning;
  EXPECT_EQ(GetAboutStatus(state).status, VersionUpdater::CHECKING);
}

TEST(KoanAboutStatusTest, NothingKnownSaysNothing) {
  AboutState state = UpToDate();
  state.latest_version.clear();
  EXPECT_EQ(GetAboutStatus(state).status, VersionUpdater::DISABLED);
}

TEST(KoanAboutStatusTest, FailedCheckIsAPlainSentence) {
  AboutState state = UpToDate();
  state.check_failed = true;
  const AboutStatus status = GetAboutStatus(state);
  // Not FAILED: no Chromium error code, no "Learn more" to Google's help.
  EXPECT_EQ(status.status, kCheckNotice);
  EXPECT_NE(status.status, VersionUpdater::FAILED);
  EXPECT_TRUE(Contains(status.message, u"couldn't check for updates"));
  EXPECT_FALSE(Contains(status.message, u"error code"));
}

TEST(KoanAboutStatusTest, FailedCheckStillShowsANewerRelease) {
  AboutState state = UpToDate();
  state.latest_version = kNewer;
  state.check_failed = true;
  const AboutStatus status = GetAboutStatus(state);
  EXPECT_EQ(status.status, kReleaseNotice);
  EXPECT_EQ(status.version, kNewer);
}

TEST(KoanAboutStatusTest, ChecksTurnedOff) {
  AboutState state = UpToDate();
  state.checks_enabled = false;
  const AboutStatus status = GetAboutStatus(state);
  EXPECT_EQ(status.status, kCheckNotice);
  EXPECT_TRUE(Contains(status.message, u"Checking for updates is off"));
  // A link to the setting, in this tab.
  EXPECT_TRUE(
      Contains(status.message, u"<a href=\"chrome://settings/koan/looks\">"));
  EXPECT_FALSE(ShouldCheckForAbout(state, base::Time(), base::Time::Now()));
  // Also over what the installer was doing.
  AboutState downloading = Installing(Stage::kDownloading, 50);
  downloading.checks_enabled = false;
  EXPECT_EQ(GetAboutStatus(downloading).status, kCheckNotice);
}

TEST(KoanAboutStatusTest, ReadyToRelaunch) {
  AboutState state = Installing(Stage::kReady);
  state.ready = true;
  const AboutStatus status = GetAboutStatus(state);
  // The page's "Nearly up to date!" and Relaunch.
  EXPECT_EQ(status.status, VersionUpdater::NEARLY_UPDATED);
  EXPECT_EQ(status.version, kNewer);
  EXPECT_FALSE(ShouldCheckForAbout(state, base::Time(), base::Time::Now()));
  // A staged update installs on restart with checks off too, as Firefox's.
  state.checks_enabled = false;
  EXPECT_EQ(GetAboutStatus(state).status, VersionUpdater::NEARLY_UPDATED);
}

TEST(KoanAboutStatusTest, Downloading) {
  AboutStatus status = GetAboutStatus(Installing(Stage::kDownloading, 42));
  EXPECT_EQ(status.status, VersionUpdater::UPDATING);
  EXPECT_EQ(status.progress, 42);
  EXPECT_EQ(status.version, kNewer);
  // No progress known yet: the page says "Updating" without a percentage.
  status = GetAboutStatus(Installing(Stage::kDownloading, -1));
  EXPECT_EQ(status.status, VersionUpdater::UPDATING);
  EXPECT_EQ(status.progress, 0);
  EXPECT_EQ(GetAboutStatus(Installing(Stage::kDownloading, 150)).progress, 100);
}

TEST(KoanAboutStatusTest, Preparing) {
  const AboutStatus status = GetAboutStatus(Installing(Stage::kPreparing, 80));
  EXPECT_EQ(status.status, VersionUpdater::UPDATING);
  EXPECT_EQ(status.progress, 0);
}

TEST(KoanAboutStatusTest, WaitingForTheUser) {
  const AboutStatus status = GetAboutStatus(Installing(Stage::kWaitingForUser));
  EXPECT_EQ(status.status, kReleaseNotice);
  EXPECT_TRUE(Contains(status.message, u"Choose Update"));
  EXPECT_TRUE(Contains(status.message, kReleaseLink));
}

TEST(KoanAboutStatusTest, ManualInstallSaysWhyAndLinksTheRelease) {
  const struct {
    std::optional<Blocker> blocker;
    std::u16string_view says;
  } kCases[] = {
      {Blocker::kTranslocated, u"read-only place"},
      {Blocker::kReadOnly, u"read-only disk"},
      {Blocker::kNotWritable, u"can't write to the folder"},
      {Blocker::kNoRenameSwap, u"can't swap in a new version"},
      {Blocker::kHeld, u"didn't install correctly before"},
      {Blocker::kUnsupported, u"can't install it here by itself"},
      {Blocker::kNoFile, u"can't install it here by itself"},
      {std::nullopt, u"couldn't download or verify Koan 0.0.4"},
  };
  for (const auto& test : kCases) {
    SCOPED_TRACE(base::UTF16ToUTF8(test.says));
    const AboutStatus status =
        GetAboutStatus(Installing(Stage::kManual, -1, test.blocker));
    EXPECT_EQ(status.status, kReleaseNotice);
    EXPECT_EQ(status.version, kNewer);
    EXPECT_TRUE(Contains(status.message, test.says))
        << base::UTF16ToUTF8(status.message);
    EXPECT_TRUE(Contains(status.message, kReleaseLink))
        << base::UTF16ToUTF8(status.message);
  }
}

TEST(KoanAboutStatusTest, NewerReleaseNotTakenYet) {
  // The Flatpak waits for its repository to serve the release.
  const AboutStatus status = GetAboutStatus(Installing(Stage::kIdle));
  EXPECT_EQ(status.status, kReleaseNotice);
  EXPECT_EQ(status.version, kNewer);
  EXPECT_TRUE(Contains(status.message, u"install it in the background"));
}

TEST(KoanAboutStatusTest, NewerReleaseWithoutAnInstaller) {
  // Linux outside the Flatpak: Koan only tells about releases.
  AboutState state = UpToDate();
  state.latest_version = kNewer;
  const AboutStatus status = GetAboutStatus(state);
  EXPECT_EQ(status.status, kReleaseNotice);
  EXPECT_EQ(status.message,
            base::StrCat({u"Koan 0.0.4 is out. Download it from its ",
                          kReleaseLink, u"."}));
}

constexpr char kNightly[] = "0.0.4-alpha.1.nightly.20261205012300";
constexpr char kLaterNightly[] = "0.0.4-alpha.1.nightly.20261206013000";

TEST(KoanAboutStatusTest, NamesNightliesByTheirTime) {
  AboutState state = UpToDate();
  state.channel = UpdateChannel::kNightly;
  state.running_version = kNightly;
  state.latest_version = kLaterNightly;
  const AboutStatus status = GetAboutStatus(state);
  EXPECT_EQ(status.status, kReleaseNotice);
  EXPECT_EQ(status.version, kLaterNightly);
  // Not its long version, and its page is the rolling pre-release's.
  EXPECT_TRUE(
      Contains(status.message, u"Koan Nightly 2026-12-06 01:30 UTC is out."))
      << base::UTF16ToUTF8(status.message);
  EXPECT_FALSE(Contains(status.message, u"tag/v0.0.4"))
      << base::UTF16ToUTF8(status.message);
}

TEST(KoanAboutStatusTest, SaysTheNightlyChannelIsUpToDate) {
  AboutState state = UpToDate();
  state.channel = UpdateChannel::kNightly;
  state.build_channel = UpdateChannel::kNightly;
  state.running_version = kNightly;
  state.latest_version = kNightly;
  const AboutStatus status = GetAboutStatus(state);
  EXPECT_EQ(status.status, kCheckNotice);
  EXPECT_EQ(status.message, u"Koan is up to date on the Nightly channel.");
}

// A nightly switched to Releases: the latest release is older, and Koan
// never goes back.
TEST(KoanAboutStatusTest, NightlyOnReleasesWaitsForANewerRelease) {
  AboutState state = UpToDate();
  state.build_channel = UpdateChannel::kNightly;
  state.running_version = kNightly;
  state.latest_version = "0.0.4-alpha.1";
  AboutStatus status = GetAboutStatus(state);
  EXPECT_EQ(status.status, kCheckNotice);
  EXPECT_TRUE(Contains(status.message,
                       u"you'll get the next release newer than this build"))
      << base::UTF16ToUTF8(status.message);
  EXPECT_TRUE(Contains(status.message, u"(the latest is Koan 0.0.4-alpha.1)"))
      << base::UTF16ToUTF8(status.message);
  // Right after the switch, before the check says which is the latest.
  state.latest_version.clear();
  status = GetAboutStatus(state);
  EXPECT_EQ(status.status, kCheckNotice);
  EXPECT_TRUE(Contains(status.message, u"never goes back to an older version"))
      << base::UTF16ToUTF8(status.message);
  // Once a newer release is out, it is offered as any release is.
  state.latest_version = "0.0.4-alpha.2";
  status = GetAboutStatus(state);
  EXPECT_EQ(status.status, kReleaseNotice);
  EXPECT_EQ(status.version, "0.0.4-alpha.2");
}

TEST(KoanAboutStatusTest, NightlyChannelWithoutItsKey) {
  AboutState state = UpToDate();
  state.channel = UpdateChannel::kNightly;
  state.channel_built_in = false;
  const AboutStatus status = GetAboutStatus(state);
  EXPECT_EQ(status.status, kCheckNotice);
  EXPECT_TRUE(Contains(status.message, u"can't check for nightlies yet"))
      << base::UTF16ToUTF8(status.message);
  EXPECT_FALSE(ShouldCheckForAbout(state, base::Time(), base::Time::Now()));
}

// The Flatpak installed from the other channel's remote: the command that
// moves it, never the .flatpak file's.
TEST(KoanAboutStatusTest, FlatpakFromTheOtherRemoteShowsTheMove) {
  AboutState to_nightly = UpToDate();
  to_nightly.channel = UpdateChannel::kNightly;
  to_nightly.flatpak_move = true;
  to_nightly.latest_version = kNightly;
  AboutStatus status = GetAboutStatus(to_nightly);
  EXPECT_EQ(status.status, kReleaseNotice);
  EXPECT_TRUE(
      Contains(status.message, u"Koan Nightly 2026-12-05 01:23 UTC is out."))
      << base::UTF16ToUTF8(status.message);
  EXPECT_TRUE(Contains(
      status.message,
      base::UTF8ToUTF16(FlatpakChannelMoveCommand(UpdateChannel::kNightly))
          .substr(0, 40)))
      << base::UTF16ToUTF8(status.message);
  EXPECT_FALSE(Contains(status.message, u".flatpak "));
  // In monospace: the page keeps <kbd> (parse_html_subset.ts).
  EXPECT_TRUE(Contains(status.message, u"<kbd>flatpak remote-add"))
      << base::UTF16ToUTF8(status.message);
  // Before anything is found (or with no check at all).
  to_nightly.latest_version.clear();
  status = GetAboutStatus(to_nightly);
  EXPECT_EQ(status.status, kCheckNotice);
  EXPECT_TRUE(Contains(status.message, u"flatpak remote-add"))
      << base::UTF16ToUTF8(status.message);

  AboutState to_releases = UpToDate();
  to_releases.build_channel = UpdateChannel::kNightly;
  to_releases.flatpak_move = true;
  to_releases.running_version = kNightly;
  to_releases.latest_version = "0.0.4-alpha.1";
  status = GetAboutStatus(to_releases);
  EXPECT_EQ(status.status, kCheckNotice);
  EXPECT_TRUE(Contains(status.message, u"never goes back"))
      << base::UTF16ToUTF8(status.message);
  EXPECT_TRUE(Contains(status.message, u"koan.flatpakrepo"))
      << base::UTF16ToUTF8(status.message);
  to_releases.latest_version = "0.0.4-alpha.2";
  status = GetAboutStatus(to_releases);
  EXPECT_EQ(status.status, kReleaseNotice);
  EXPECT_TRUE(Contains(status.message, u"Koan 0.0.4-alpha.2 is out."))
      << base::UTF16ToUTF8(status.message);
}

TEST(KoanAboutStatusTest, ChannelNotes) {
  // The build's own channel.
  EXPECT_EQ(GetChannelNote(UpdateChannel::kRelease, UpdateChannel::kRelease,
                           true, false, true)
                .text,
            "");
  ChannelNote note = GetChannelNote(UpdateChannel::kNightly,
                                    UpdateChannel::kNightly, true, true, false);
  EXPECT_TRUE(note.text.starts_with("A new build every night")) << note.text;
  EXPECT_TRUE(note.command.empty());
  // No nightly key yet: says so, nothing else.
  note = GetChannelNote(UpdateChannel::kNightly, UpdateChannel::kRelease, false,
                        false, true);
  EXPECT_EQ(note.text,
            "This build of Koan can't check for nightlies yet, so it won't "
            "update while Nightly is chosen.");
  EXPECT_TRUE(note.command.empty());
  // A nightly on Releases: no downgrade.
  note = GetChannelNote(UpdateChannel::kRelease, UpdateChannel::kNightly, true,
                        false, false);
  EXPECT_TRUE(note.text.starts_with(
      "Koan never goes back to an older version: you'll get the next release "
      "newer than this build."))
      << note.text;
  // The Mac: one keychain prompt for the other certificate.
  note = GetChannelNote(UpdateChannel::kNightly, UpdateChannel::kRelease, true,
                        true, false);
  EXPECT_NE(note.text.find("macOS may ask once"), std::string::npos)
      << note.text;
  EXPECT_TRUE(note.command.empty());
  // The Flatpak: the remote's command, each way.
  note = GetChannelNote(UpdateChannel::kNightly, UpdateChannel::kRelease, true,
                        false, true);
  EXPECT_EQ(note.command, FlatpakChannelMoveCommand(UpdateChannel::kNightly));
  EXPECT_EQ(note.text.find("macOS"), std::string::npos) << note.text;
  note = GetChannelNote(UpdateChannel::kRelease, UpdateChannel::kNightly, true,
                        false, true);
  EXPECT_EQ(note.command, FlatpakChannelMoveCommand(UpdateChannel::kRelease));
  EXPECT_NE(note.text.find("Once that release is out"), std::string::npos)
      << note.text;
}

// The page CHECKs that only UPDATING has progress, and must never show
// Chromium's updater's error.
TEST(KoanAboutStatusTest, EveryStateKeepsThePagesRules) {
  std::vector<AboutState> states;
  for (Stage stage : {Stage::kIdle, Stage::kWaitingForUser, Stage::kDownloading,
                      Stage::kPreparing, Stage::kReady, Stage::kManual}) {
    states.push_back(Installing(stage, 30));
  }
  states.push_back(UpToDate());
  AboutState failed = UpToDate();
  failed.check_failed = true;
  states.push_back(failed);
  AboutState off = Installing(Stage::kDownloading, 30);
  off.checks_enabled = false;
  states.push_back(off);
  AboutState no_key = UpToDate();
  no_key.channel = UpdateChannel::kNightly;
  no_key.channel_built_in = false;
  states.push_back(no_key);
  AboutState move = Installing(Stage::kIdle);
  move.channel = UpdateChannel::kNightly;
  move.flatpak_move = true;
  states.push_back(move);
  for (const AboutState& state : states) {
    const AboutStatus status = GetAboutStatus(state);
    EXPECT_TRUE(status.status == VersionUpdater::UPDATING ||
                status.progress == 0);
    EXPECT_NE(status.status, VersionUpdater::FAILED);
    EXPECT_NE(status.status, VersionUpdater::DISABLED_BY_ADMIN);
    EXPECT_FALSE(Contains(status.message, u"error code"));
  }
}

TEST(KoanAboutStatusTest, ChecksWhenNothingRecentIsKnown) {
  const base::Time now = base::Time::Now();
  const AboutState state = UpToDate();
  // None this launch.
  EXPECT_TRUE(ShouldCheckForAbout(state, base::Time(), now));
  // One that succeeded just now: no second request.
  EXPECT_FALSE(ShouldCheckForAbout(state, now - base::Minutes(1), now));
  EXPECT_FALSE(ShouldCheckForAbout(
      state, now - kAboutCheckFreshness + base::Seconds(1), now));
  EXPECT_TRUE(ShouldCheckForAbout(state, now - kAboutCheckFreshness, now));
  // The clock went back.
  EXPECT_TRUE(ShouldCheckForAbout(state, now + base::Hours(1), now));
}

TEST(KoanAboutStatusTest, NoSecondRequestWhileBusy) {
  const base::Time now = base::Time::Now();
  AboutState checking = UpToDate();
  checking.checking = true;
  EXPECT_FALSE(ShouldCheckForAbout(checking, base::Time(), now));
  EXPECT_FALSE(ShouldCheckForAbout(Installing(Stage::kDownloading, 10),
                                   base::Time(), now));
  EXPECT_FALSE(
      ShouldCheckForAbout(Installing(Stage::kPreparing), base::Time(), now));
  // A newer release may replace one that waits for Update or the release
  // page.
  EXPECT_TRUE(ShouldCheckForAbout(Installing(Stage::kWaitingForUser),
                                  base::Time(), now));
  EXPECT_TRUE(
      ShouldCheckForAbout(Installing(Stage::kManual), base::Time(), now));
}

TEST(KoanAboutStatusTest, DownloadPercent) {
  EXPECT_EQ(DownloadPercent(0, 200), 0);
  EXPECT_EQ(DownloadPercent(50, 200), 25);
  EXPECT_EQ(DownloadPercent(199, 200), 99);
  EXPECT_EQ(DownloadPercent(200, 200), 100);
  EXPECT_EQ(DownloadPercent(300, 200), 100);
  EXPECT_EQ(DownloadPercent(10, 0), -1);
  EXPECT_EQ(DownloadPercent(-1, 200), -1);
  // A 200 MB disk image doesn't overflow.
  EXPECT_EQ(DownloadPercent(int64_t{150} << 20, int64_t{200} << 20), 75);
}

}  // namespace
}  // namespace koan::updates
