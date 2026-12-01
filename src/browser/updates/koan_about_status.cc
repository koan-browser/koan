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

// Why Koan can't install `version` itself, and where to get it instead.
std::u16string ManualMessage(std::string_view version,
                             std::optional<Blocker> blocker) {
  const std::u16string koan_version = base::StrCat({u"Koan ", Html(version)});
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
            base::StrCat({u"Koan ", Html(install_version),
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
  if (state.checking) {
    result.status = VersionUpdater::CHECKING;
    return result;
  }
  if (!state.latest_version.empty() &&
      IsNewerVersion(state.latest_version, state.running_version)) {
    const std::u16string koan_version =
        base::StrCat({u"Koan ", Html(state.latest_version)});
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
  if (!state.latest_version.empty()) {
    result.status = VersionUpdater::UPDATED;
    return result;
  }
  // Nothing known yet, and no check running: say nothing.
  return result;
}

bool ShouldCheckForAbout(const AboutState& state,
                         base::Time last_success,
                         base::Time now) {
  if (!state.supported || !state.checks_enabled || state.checking ||
      state.ready) {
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

int DownloadPercent(int64_t done, int64_t size) {
  if (size <= 0 || done < 0) {
    return -1;
  }
  return static_cast<int>(std::clamp<int64_t>(done * 100 / size, 0, 100));
}

}  // namespace koan::updates
