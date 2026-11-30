// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UPDATES_KOAN_FLATPAK_UPDATE_LOGIC_H_
#define KOAN_BROWSER_UPDATES_KOAN_FLATPAK_UPDATE_LOGIC_H_

#include <stdint.h>

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/functional/function_ref.h"
#include "base/time/time.h"

// What Koan decides when its Flatpak updates itself (#638): through Flatpak's
// portal (org.freedesktop.portal.Flatpak), from Koan's Flatpak repository on
// GitHub Pages, which the release's .flatpak names as the app's origin.
//
// The portal's update monitor tells Koan which commit the origin serves
// (UpdateAvailable's remote-commit), and UpdateMonitor.Update installs the
// origin's newest commit, GPG-verified by Flatpak with the repository's key.
// Koan asks for that only when the commit the origin serves is the one the
// release's signed manifest names (UpdateInfo::flatpak_commit, Ed25519 with
// the key built into the app). So an update needs both the repository's GPG
// signature and the release's: a repository that serves anything else (an
// older release, another build, nothing) only gets #549's notice.
//
// Pure and platform-neutral, so the unit tests run anywhere. The D-Bus calls
// are koan_flatpak_portal.h's; the order of things is
// koan_flatpak_installer.cc's, with koan_update_install_logic.h's InstallFlow.
namespace koan::updates {

// What UpdateAvailable reports: the commit this instance runs, the one
// installed (newer if an update is installed but not running yet), and the
// one the origin serves.
struct PortalCommits {
  std::string running;
  std::string installed;
  std::string remote;
};

// Where the signed commit stands.
enum class RepoState {
  // Nothing reported yet, or the origin still serves what is installed (the
  // release isn't in the repository yet): wait for the next report.
  kWaiting,
  // The origin serves the signed commit: update.
  kServed,
  // The signed commit is installed (by Koan before a restart, or by
  // `flatpak update`), not running yet: restart to update.
  kInstalled,
  // This instance runs it already.
  kRunning,
  // The origin serves another commit than the signed one: don't update.
  kMismatch,
  // The manifest signs no commit (or one that didn't verify).
  kUnsigned,
};

RepoState CheckRepo(std::string_view signed_commit,
                    const std::optional<PortalCommits>& reported);

// Whether `text` is an OSTree checksum: 64 lowercase hex digits.
bool IsOstreeChecksum(std::string_view text);

// The portal polls the origin every 30 minutes (flatpak-portal's
// --poll-timeout default), the first time 30 minutes after the first monitor
// is created. If the origin hasn't served the signed commit this long after
// the release was found (no origin: a bundle without one, a build run outside
// a repository; or one that never got the release), the notice says where to
// download it instead.
inline constexpr base::TimeDelta kRepoWait = base::Minutes(75);

// UpdateMonitor's Progress signal: status (flatpak-portal.c's
// PROGRESS_STATUS_*), and the operation's progress.
enum class PortalStatus : uint32_t {
  kRunning = 0,
  // Nothing to update: what the origin serves is installed.
  kEmpty = 1,
  kDone = 2,
  kError = 3,
};

struct PortalProgress {
  uint32_t status = 0;
  uint32_t op = 0;
  uint32_t n_ops = 0;
  // Of the current operation, 0 to 100.
  uint32_t progress = 0;
  std::string error;
  std::string error_message;
};

// What a Progress signal means for the update.
enum class UpdateProgress {
  kRunning,
  // Installed: done, or nothing to do (the newest commit was installed
  // already).
  kInstalled,
  kFailed,
};
UpdateProgress ClassifyProgress(const PortalProgress& progress);

// The whole update's progress, 0 to 100, over all of its operations (the
// runtime's too, if it needed one).
int OverallPercent(const PortalProgress& progress);

// Spawn's flags (org.freedesktop.portal.Flatpak.xml).
inline constexpr uint32_t kSpawnLatestVersion = 2;

// The file descriptor the relauncher reads in the new instance (Spawn's
// fds), and the line Koan writes to it when it terminates for a restart.
inline constexpr uint32_t kRelaunchFd = 3;
inline constexpr char kRelaunchLine[] = "restart\n";

// The Flatpak's launcher (/app/bin/koan, cobalt and zypak).
inline constexpr char kFlatpakLauncher[] = "/app/bin/koan";

// Spawn's argv for "Restart to update": a shell in a new instance of the
// installed (newest) version that waits on kRelaunchFd. When the running
// Koan writes kRelaunchLine and has exited (the pipe's end of file: its
// profile is no longer in use), it starts the launcher with `relaunch_args`;
// when it exits without the line (the restart didn't happen, or Koan
// crashed), it does nothing.
std::vector<std::string> RelauncherArgv(
    const std::vector<std::string>& relaunch_args);

// What Koan's sandbox sets that the relauncher needs too (Spawn's envs):
// Flatpak's own values in every sandbox (the launcher is found on PATH, in
// /app/bin; XDG_DATA_DIRS and XDG_CONFIG_DIRS hold the app's and the
// runtime's folders; the sandbox's XDG_RUNTIME_DIR, where the BaseApp's
// flextop-init keeps its lock). Flatpak 1.18's portal starts the relauncher
// with the host's values instead.
inline constexpr const char* kRelauncherEnvironment[] = {
    "PATH", "XDG_DATA_DIRS", "XDG_CONFIG_DIRS", "XDG_RUNTIME_DIR", "SHELL"};

// kRelauncherEnvironment's variables that `get` has, with their values.
std::vector<std::pair<std::string, std::string>> RelauncherEnvironment(
    base::FunctionRef<std::optional<std::string>(std::string_view)> get);

}  // namespace koan::updates

#endif  // KOAN_BROWSER_UPDATES_KOAN_FLATPAK_UPDATE_LOGIC_H_
