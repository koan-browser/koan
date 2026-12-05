// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/updates/koan_update_source.h"

#include <algorithm>
#include <string>
#include <vector>

#include "base/command_line.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "build/build_config.h"
#include "koan/browser/updates/buildflags.h"
#include "koan/browser/updates/koan_update_install_logic.h"
#include "koan/browser/updates/koan_update_public_key.h"

namespace koan::updates {

UpdateSource::UpdateSource() = default;
UpdateSource::UpdateSource(const UpdateSource&) = default;
UpdateSource& UpdateSource::operator=(const UpdateSource&) = default;
UpdateSource::~UpdateSource() = default;

bool UpdateTestHooksBuilt() {
  return BUILDFLAG(KOAN_UPDATE_TEST_HOOKS);
}

PublicKey BuiltInPublicKey() {
  PublicKey key;
  std::ranges::copy(kBuiltInPublicKey, key.begin());
  return key;
}

std::optional<PublicKey> BuiltInNightlyPublicKey() {
  // The header says at build time whether the owner has committed the key
  // and the certificate (public_key_header.py).
  if constexpr (!kHasBuiltInNightlyPublicKey) {
    return std::nullopt;
  } else {
#if BUILDFLAG(IS_MAC)
    // A nightly found could never be installed.
    if (NightlyCodeRequirement().empty()) {
      return std::nullopt;
    }
#endif
    PublicKey key;
    std::ranges::copy(kBuiltInNightlyPublicKey, key.begin());
    return key;
  }
}

std::string NightlyCodeRequirement() {
  if constexpr (std::string_view(kNightlyCertificateSha1).empty()) {
    return std::string();
  } else {
    return CertificateCodeRequirement(kNightlyCertificateSha1);
  }
}

UpdateChannel BuildChannel() {
#if BUILDFLAG(KOAN_NIGHTLY_BUILD)
  return UpdateChannel::kNightly;
#else
  return UpdateChannel::kRelease;
#endif
}

bool IsChannelBuiltIn(UpdateChannel channel) {
  return channel == UpdateChannel::kRelease ||
         BuiltInNightlyPublicKey().has_value();
}

std::string CodeRequirementFor(const UpdateSource& source,
                               std::string_view version) {
  return ChannelOfVersion(version) == UpdateChannel::kNightly
             ? source.nightly_code_requirement
             : source.code_requirement;
}

UpdateSource GetUpdateSource(const base::CommandLine& command_line,
                             UpdateChannel channel) {
  UpdateSource source;
  source.channel = channel;
  // Empty for a nightly on a platform without nightlies.
  source.manifest_url =
      ManifestUrl(channel, CurrentPlatform().value_or(std::string_view()));
  source.public_key = channel == UpdateChannel::kNightly
                          ? BuiltInNightlyPublicKey()
                          : std::optional<PublicKey>(BuiltInPublicKey());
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
      // Whichever channel the version staged is of.
      source.code_requirement = "=" + requirement;
      source.nightly_code_requirement = source.code_requirement;
      overrides.push_back("requiring " + source.code_requirement);
    } else {
      LOG(ERROR) << "--" << kCodeRequirementSwitch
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
