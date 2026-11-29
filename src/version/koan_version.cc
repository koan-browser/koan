// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/version/koan_version.h"

#include "base/strings/strcat.h"
#include "components/version_info/version_info.h"
#include "koan/version/koan_version_values.h"

namespace koan::version {

namespace {

// U+00B7 MIDDLE DOT, as in the release titles.
constexpr std::string_view kChromiumSeparator = " · Chromium ";

// The length of a commit in the build's file names (linux_package.sh).
constexpr size_t kShortCommitLength = 7;

}  // namespace

std::string_view Full() {
  return KOAN_VERSION_FULL;
}

std::string DisplayVersion() {
  return FormatDisplayVersion(KOAN_VERSION_SHORT, KOAN_VERSION_LABEL,
                              version_info::GetVersionNumber());
}

std::string FormatDisplayVersion(std::string_view short_version,
                                 std::string_view label,
                                 std::string_view chromium_version) {
  if (label.empty()) {
    return base::StrCat({short_version, kChromiumSeparator, chromium_version});
  }
  return base::StrCat(
      {short_version, " (", label, ")", kChromiumSeparator, chromium_version});
}

std::string_view Commit() {
  return KOAN_VERSION_COMMIT;
}

std::string CommandLineVersion() {
  return FormatCommandLineVersion(KOAN_VERSION_FULL, KOAN_VERSION_COMMIT,
                                  version_info::GetVersionNumber());
}

std::string FormatCommandLineVersion(std::string_view full_version,
                                     std::string_view commit,
                                     std::string_view chromium_version) {
  return base::StrCat({full_version, " (", commit.substr(0, kShortCommitLength),
                       ")", kChromiumSeparator, chromium_version});
}

}  // namespace koan::version
