// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UPDATES_KOAN_UPDATE_SOURCE_H_
#define KOAN_BROWSER_UPDATES_KOAN_UPDATE_SOURCE_H_

#include <optional>
#include <string>

#include "base/time/time.h"

#include "koan/browser/updates/koan_update_logic.h"
#include "url/gurl.h"

namespace base {
class CommandLine;
}

// Where updates come from and the key they must be signed with.
//
// A build people install trusts only the keys built in from
// koan_update_public_key.txt and koan_update_nightly_public_key.txt, and
// only kManifestUrl and NightlyManifestUrl(). For development and tests, a
// build made with the GN arg koan_update_test_hooks (BUILD.gn; off by
// default, and never on in what release.yml or the nightlies build) also
// takes these switches:
//
//   --koan-update-manifest-url=<http(s) URL>         fetch this release
//       manifest instead
//   --koan-update-public-key=<base64>                trust this release key
//       instead
//   --koan-update-nightly-manifest-url=<http(s) URL> fetch this nightly
//       manifest instead
//   --koan-update-nightly-public-key=<base64>        trust this nightly key
//       instead
//   --koan-update-download-url=<http(s) URL>         on the Mac, download
//       the update's file from here (a local server) instead of its URL
//   --koan-update-code-requirement=<text>            on the Mac, require
//       this of a staged release copy's signature (codesign -R) instead of
//       the release certificate, e.g. `certificate leaf = H"<sha1>"`
//   --koan-update-nightly-code-requirement=<text>    same for a staged
//       nightly copy instead of the nightly certificate
//   --koan-update-repo-wait=<seconds>                in the Linux Flatpak,
//       give up on the origin serving the signed commit after this long
//       instead of kRepoWait (koan_flatpak_update_logic.h)
//
// Without that arg the switches aren't compiled in. Either way the release
// URL checks (IsReleaseDownloadUrl(), IsReleasesPageUrl()) stay as they are,
// and a download must still match the size and SHA-256 the manifest signs.
namespace koan::updates {

inline constexpr char kManifestUrlSwitch[] = "koan-update-manifest-url";
inline constexpr char kPublicKeySwitch[] = "koan-update-public-key";
inline constexpr char kNightlyManifestUrlSwitch[] =
    "koan-update-nightly-manifest-url";
inline constexpr char kNightlyPublicKeySwitch[] =
    "koan-update-nightly-public-key";
inline constexpr char kDownloadUrlSwitch[] = "koan-update-download-url";
inline constexpr char kCodeRequirementSwitch[] = "koan-update-code-requirement";
inline constexpr char kNightlyCodeRequirementSwitch[] =
    "koan-update-nightly-code-requirement";
inline constexpr char kRepoWaitSwitch[] = "koan-update-repo-wait";

struct UpdateSource {
  UpdateSource();
  UpdateSource(const UpdateSource&);
  UpdateSource& operator=(const UpdateSource&);
  UpdateSource(UpdateSource&&);
  UpdateSource& operator=(UpdateSource&&);
  ~UpdateSource();

  GURL manifest_url;
  PublicKey public_key = {};
  GURL nightly_manifest_url;
  PublicKey nightly_public_key = {};
  // Where to download the release's file from instead of its URL; empty:
  // its URL.
  GURL download_url;
  // What codesign must find in a staged copy's signature (codesign -R):
  // ReleaseCodeRequirement() / NightlyCodeRequirement() unless overridden.
  std::string code_requirement;
  std::string nightly_code_requirement;
  // How long the Flatpak waits for its origin to serve the signed commit;
  // unset: kRepoWait.
  std::optional<base::TimeDelta> repo_wait;
  // Whether a switch changed any of these (test hook builds only).
  bool overridden = false;

  const std::string& CodeRequirementFor(UpdateChannel channel) const;
};

// Whether this build was made with koan_update_test_hooks.
bool UpdateTestHooksBuilt();

// The keys built in from koan_update_public_key.txt and
// koan_update_nightly_public_key.txt.
PublicKey BuiltInPublicKey();
PublicKey BuiltInNightlyPublicKey();

// The built-in URLs, keys and code requirements, unless test hooks are built
// in and `command_line` overrides them. A switch with a bad value is ignored
// (logged), so the real source stays.
UpdateSource GetUpdateSource(const base::CommandLine& command_line);

}  // namespace koan::updates

#endif  // KOAN_BROWSER_UPDATES_KOAN_UPDATE_SOURCE_H_
