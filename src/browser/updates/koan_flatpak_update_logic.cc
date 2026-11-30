// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/updates/koan_flatpak_update_logic.h"

#include <algorithm>

#include "base/strings/string_util.h"

namespace koan::updates {

namespace {

// Reads kRelaunchFd's first line; without kRelaunchLine's, gives up. Else it
// reads to the end of file (every copy of the write end closed: the old
// Koan's browser process has exited) and starts Koan. A POSIX shell's
// builtins only: the runtime's /bin/sh, nothing from the app.
constexpr char kRelauncherScript[] =
    "read -r line <&3 || exit 0; "
    "[ \"$line\" = restart ] || exit 0; "
    "while read -r _ <&3; do :; done; "
    "exec \"$@\"";

}  // namespace

bool IsOstreeChecksum(std::string_view text) {
  return text.size() == 64 && std::ranges::all_of(text, [](char c) {
           return base::IsAsciiDigit(c) || (c >= 'a' && c <= 'f');
         });
}

RepoState CheckRepo(std::string_view signed_commit,
                    const std::optional<PortalCommits>& reported) {
  if (!IsOstreeChecksum(signed_commit)) {
    return RepoState::kUnsigned;
  }
  if (!reported) {
    return RepoState::kWaiting;
  }
  if (reported->running == signed_commit) {
    return RepoState::kRunning;
  }
  if (reported->installed == signed_commit) {
    return RepoState::kInstalled;
  }
  if (reported->remote == signed_commit) {
    return RepoState::kServed;
  }
  // The portal reports the installed commit as the remote one when it can't
  // reach the origin (or there is none); and a repository that still serves
  // what is installed hasn't got the release yet.
  if (reported->remote.empty() || reported->remote == reported->installed ||
      reported->remote == reported->running) {
    return RepoState::kWaiting;
  }
  return RepoState::kMismatch;
}

UpdateProgress ClassifyProgress(const PortalProgress& progress) {
  switch (progress.status) {
    case static_cast<uint32_t>(PortalStatus::kRunning):
      return UpdateProgress::kRunning;
    case static_cast<uint32_t>(PortalStatus::kEmpty):
    case static_cast<uint32_t>(PortalStatus::kDone):
      return UpdateProgress::kInstalled;
    default:
      return UpdateProgress::kFailed;
  }
}

int OverallPercent(const PortalProgress& progress) {
  if (progress.n_ops == 0) {
    return 0;
  }
  const uint64_t done = uint64_t{std::min(progress.op, progress.n_ops)} * 100 +
                        std::min<uint32_t>(progress.progress, 100);
  return static_cast<int>(std::min<uint64_t>(done / progress.n_ops, 100));
}

std::vector<std::string> RelauncherArgv(
    const std::vector<std::string>& relaunch_args) {
  std::vector<std::string> argv = {"/bin/sh", "-c", kRelauncherScript,
                                   "koan-relaunch", kFlatpakLauncher};
  argv.insert(argv.end(), relaunch_args.begin(), relaunch_args.end());
  return argv;
}

}  // namespace koan::updates
