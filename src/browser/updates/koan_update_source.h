// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UPDATES_KOAN_UPDATE_SOURCE_H_
#define KOAN_BROWSER_UPDATES_KOAN_UPDATE_SOURCE_H_

#include <optional>
#include <string>
#include <string_view>

#include "base/time/time.h"

#include "koan/browser/updates/koan_update_logic.h"
#include "url/gurl.h"

namespace base {
class CommandLine;
}

// Where updates come from and the key they must be signed with.
//
// A build people install trusts, for the channel it follows (Settings > Look
// and Feel > Updates > Update channel, prefs::kUpdatesChannel; #764), only
// that channel's manifest and key: kManifestUrl and the key built in from
// koan_update_public_key.txt for releases, NightlyManifestUrl() and the key
// from koan_update_nightly_public_key.txt for nightlies. On the Mac a staged
// copy must be signed with the release certificate if it is a release, and
// with the nightly certificate (scripts/ci/codesign_identity_nightly.txt) if
// it is a nightly (CodeRequirementFor()). Until the owner commits the nightly
// files (docs/RELEASING.md, "Nightlies") the build has no nightly key, and
// the nightly channel checks nothing.
//
// For development and tests, a build made with the GN arg
// koan_update_test_hooks (BUILD.gn; off by default, and never on in what
// release.yml or the nightlies build) also takes these switches:
//
//   --koan-update-manifest-url=<http(s) URL>  fetch this manifest instead of
//       the channel's
//   --koan-update-public-key=<base64>         trust this key instead of the
//       channel's
//   --koan-update-download-url=<http(s) URL>  on the Mac, download the
//       release's file from here (a local server) instead of its URL
//   --koan-update-code-requirement=<text>     on the Mac, require this of the
//       staged copy's signature (codesign -R) instead of the release or
//       nightly certificate, e.g. a local signing identity's `certificate
//       leaf = H"<sha1>"`
//   --koan-update-repo-wait=<seconds>          in the Linux Flatpak, give up
//       on the origin serving the signed commit after this long instead of
//       kRepoWait (koan_flatpak_update_logic.h)
//
// Without that arg the switches aren't compiled in. Either way the release
// URL checks (IsReleaseDownloadUrl(), IsReleasesPageUrl()) and each channel's
// signed messages stay as they are, and a download must still match the size
// and SHA-256 the manifest signs.
namespace koan::updates {

inline constexpr char kManifestUrlSwitch[] = "koan-update-manifest-url";
inline constexpr char kPublicKeySwitch[] = "koan-update-public-key";
inline constexpr char kDownloadUrlSwitch[] = "koan-update-download-url";
inline constexpr char kCodeRequirementSwitch[] = "koan-update-code-requirement";
inline constexpr char kRepoWaitSwitch[] = "koan-update-repo-wait";

struct UpdateSource {
  UpdateSource();
  UpdateSource(const UpdateSource&);
  UpdateSource& operator=(const UpdateSource&);
  ~UpdateSource();

  // The channel the manifest and key below are for.
  UpdateChannel channel = UpdateChannel::kRelease;
  GURL manifest_url;
  // nullopt: this build has no key for `channel` (the nightly one before the
  // owner commits it), and checks nothing.
  std::optional<PublicKey> public_key;
  // Where to download the release's file from instead of its URL; empty:
  // its URL.
  GURL download_url;
  // What codesign must find in a staged copy's signature (codesign -R), by
  // the channel of the version staged (CodeRequirementFor()): a release's
  // ReleaseCodeRequirement(), a nightly's NightlyCodeRequirement(), unless
  // overridden. Empty: Koan doesn't install that channel's versions itself.
  std::string code_requirement;
  std::string nightly_code_requirement;
  // How long the Flatpak waits for its origin to serve the signed commit;
  // unset: kRepoWait.
  std::optional<base::TimeDelta> repo_wait;
  // Whether a switch changed any of these (test hook builds only).
  bool overridden = false;
};

// Whether this build was made with koan_update_test_hooks.
bool UpdateTestHooksBuilt();

// The key built in from koan_update_public_key.txt.
PublicKey BuiltInPublicKey();

// The key built in from koan_update_nightly_public_key.txt, if the owner has
// committed it (and, on the Mac, the nightly certificate's SHA-1, without
// which a nightly can't be installed): nullopt until then.
std::optional<PublicKey> BuiltInNightlyPublicKey();

// `=certificate leaf = H"<nightly certificate's SHA-1>"`, or empty while
// scripts/ci/codesign_identity_nightly.txt isn't committed.
std::string NightlyCodeRequirement();

// The channel this build was made for: kNightly for a develop nightly (the
// koan_nightly GN arg), else kRelease. The update channel's default, and on
// Linux the Flatpak remote Koan was installed from (koan-nightly or koan).
UpdateChannel BuildChannel();

// Whether this build has what it takes to follow `channel` (the nightly one:
// BuiltInNightlyPublicKey()).
bool IsChannelBuiltIn(UpdateChannel channel);

// `channel`'s manifest URL (for this platform) and key, the code
// requirements, unless test hooks are built in and `command_line` overrides
// them. A switch with a bad value is ignored (logged), so the real source
// stays.
UpdateSource GetUpdateSource(const base::CommandLine& command_line,
                             UpdateChannel channel = UpdateChannel::kRelease);

// What a staged copy of `version` must meet: `source`'s requirement for
// `version`'s channel (ChannelOfVersion()). Empty if there is none.
std::string CodeRequirementFor(const UpdateSource& source,
                               std::string_view version);

}  // namespace koan::updates

#endif  // KOAN_BROWSER_UPDATES_KOAN_UPDATE_SOURCE_H_
