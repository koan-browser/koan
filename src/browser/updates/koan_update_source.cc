// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/updates/koan_update_source.h"

#include <algorithm>
#include <string>
#include <vector>

#include "base/command_line.h"
#include "base/logging.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "koan/browser/updates/buildflags.h"
#include "koan/browser/updates/koan_update_install_logic.h"
#include "koan/browser/updates/koan_update_public_key.h"

namespace koan::updates {

UpdateSource::UpdateSource() = default;
UpdateSource::UpdateSource(const UpdateSource&) = default;
UpdateSource& UpdateSource::operator=(const UpdateSource&) = default;
UpdateSource::UpdateSource(UpdateSource&&) = default;
UpdateSource& UpdateSource::operator=(UpdateSource&&) = default;
UpdateSource::~UpdateSource() = default;

const std::string& UpdateSource::CodeRequirementFor(
    UpdateChannel channel) const {
  return channel == UpdateChannel::kNightly ? nightly_code_requirement
                                            : code_requirement;
}

bool UpdateTestHooksBuilt() {
  return BUILDFLAG(KOAN_UPDATE_TEST_HOOKS);
}

PublicKey BuiltInPublicKey() {
  PublicKey key;
  std::ranges::copy(kBuiltInPublicKey, key.begin());
  return key;
}

PublicKey BuiltInNightlyPublicKey() {
  PublicKey key;
  std::ranges::copy(kBuiltInNightlyPublicKey, key.begin());
  return key;
}

UpdateSource GetUpdateSource(const base::CommandLine& command_line) {
  UpdateSource source;
  source.manifest_url = GURL(kManifestUrl);
  source.public_key = BuiltInPublicKey();
  if (const std::optional<std::string_view> platform = CurrentPlatform()) {
    source.nightly_manifest_url = NightlyManifestUrl(*platform);
  }
  source.nightly_public_key = BuiltInNightlyPublicKey();
  source.code_requirement = ReleaseCodeRequirement();
  source.nightly_code_requirement = NightlyCodeRequirement();
#if BUILDFLAG(KOAN_UPDATE_TEST_HOOKS)
  // What the switches changed, for the log: only that (the helper, say, gets
  // only the code requirement, and never checks a manifest).
  std::vector<std::string> overrides;
  if (command_line.HasSwitch(kManifestUrlSwitch)) {
    const GURL url(command_line.GetSwitchValueASCII(kManifestUrlSwitch));
    if (url.is_valid() && url.SchemeIsHTTPOrHTTPS()) {
      source.manifest_url = url;
      overrides.push_back("checking " + url.spec());
    } else {
      LOG(ERROR) << "--" << kManifestUrlSwitch << ": not an http(s) URL";
    }
  }
  if (command_line.HasSwitch(kPublicKeySwitch)) {
    if (const std::optional<PublicKey> key = ParsePublicKey(
            command_line.GetSwitchValueASCII(kPublicKeySwitch))) {
      source.public_key = *key;
      overrides.push_back("trusting a test key");
    } else {
      LOG(ERROR) << "--" << kPublicKeySwitch
                 << ": not the base64 of a 32-byte Ed25519 key";
    }
  }
  if (command_line.HasSwitch(kNightlyManifestUrlSwitch)) {
    const GURL url(command_line.GetSwitchValueASCII(kNightlyManifestUrlSwitch));
    if (url.is_valid() && url.SchemeIsHTTPOrHTTPS()) {
      source.nightly_manifest_url = url;
      overrides.push_back("checking nightly " + url.spec());
    } else {
      LOG(ERROR) << "--" << kNightlyManifestUrlSwitch << ": not an http(s) URL";
    }
  }
  if (command_line.HasSwitch(kNightlyPublicKeySwitch)) {
    if (const std::optional<PublicKey> key = ParsePublicKey(
            command_line.GetSwitchValueASCII(kNightlyPublicKeySwitch))) {
      source.nightly_public_key = *key;
      overrides.push_back("trusting a test nightly key");
    } else {
      LOG(ERROR) << "--" << kNightlyPublicKeySwitch
                 << ": not the base64 of a 32-byte Ed25519 key";
    }
  }
  if (command_line.HasSwitch(kDownloadUrlSwitch)) {
    const GURL url(command_line.GetSwitchValueASCII(kDownloadUrlSwitch));
    if (url.is_valid() && url.SchemeIsHTTPOrHTTPS()) {
      source.download_url = url;
      overrides.push_back("downloading " + url.spec());
    } else {
      LOG(ERROR) << "--" << kDownloadUrlSwitch << ": not an http(s) URL";
    }
  }
  if (command_line.HasSwitch(kCodeRequirementSwitch)) {
    const std::string requirement =
        command_line.GetSwitchValueASCII(kCodeRequirementSwitch);
    if (!requirement.empty() && requirement[0] != '=') {
      source.code_requirement = "=" + requirement;
      overrides.push_back("requiring " + source.code_requirement);
    } else {
      LOG(ERROR) << "--" << kCodeRequirementSwitch
                 << ": not a requirement's text";
    }
  }
  if (command_line.HasSwitch(kNightlyCodeRequirementSwitch)) {
    const std::string requirement =
        command_line.GetSwitchValueASCII(kNightlyCodeRequirementSwitch);
    if (!requirement.empty() && requirement[0] != '=') {
      source.nightly_code_requirement = "=" + requirement;
      overrides.push_back("requiring nightly " +
                          source.nightly_code_requirement);
    } else {
      LOG(ERROR) << "--" << kNightlyCodeRequirementSwitch
                 << ": not a requirement's text";
    }
  }
  if (command_line.HasSwitch(kRepoWaitSwitch)) {
    int seconds = 0;
    if (base::StringToInt(command_line.GetSwitchValueASCII(kRepoWaitSwitch),
                          &seconds) &&
        seconds > 0 && seconds <= 24 * 60 * 60) {
      source.repo_wait = base::Seconds(seconds);
      overrides.push_back("waiting " + base::NumberToString(seconds) +
                          " s for the Flatpak repository");
    } else {
      LOG(ERROR) << "--" << kRepoWaitSwitch << ": not 1 to 86400 seconds";
    }
  }
  source.overridden = !overrides.empty();
  if (source.overridden) {
    LOG(WARNING) << "Update test hooks: " << base::JoinString(overrides, ", ");
  }
#endif
  return source;
}

}  // namespace koan::updates
