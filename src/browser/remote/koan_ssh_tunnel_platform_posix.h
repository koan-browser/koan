// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_REMOTE_KOAN_SSH_TUNNEL_PLATFORM_POSIX_H_
#define KOAN_BROWSER_REMOTE_KOAN_SSH_TUNNEL_PLATFORM_POSIX_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "koan/browser/remote/koan_ssh_tunnel.h"

namespace koan::remote {

// The system ssh and the shell for its supervisor: /usr/bin/ssh and /bin/sh,
// never looked up in PATH, and only if each is a regular executable file
// owned by root and writable by no one else (on macOS both are on the
// read-only, SIP-protected system volume). Empty if not. Blocking.
base::FilePath ResolveSystemSsh();
base::FilePath ResolveSystemShell();

// The real SshTunnelPlatform: launches the supervised ssh (koan_ssh_command.h)
// in a process group of its own, with a fresh 0700 askpass directory, off the
// calling sequence; probes and picks loopback ports on the thread pool.
//
// The askpass directory is in the temporary folder, or, if that is mounted
// noexec, in `helper_fallback_dir` (created 0700; the profile's folder). ssh
// isn't started if neither can run the helper (kSshExitNoHelperDir): a
// helper that fails makes ssh send an empty password. The first Launch()
// deletes the folders a crash left in `helper_fallback_dir`, on the thread
// pool (DeleteStaleSshHelperDirs()).
//
// Before each launch, `ssh -G` reads the StrictHostKeyChecking that applies
// to the host; unless it's "yes" or "ask", Koan passes
// StrictHostKeyChecking=ask, so an unknown key always goes to the Trust
// dialog.
//
// --koan-ssh-config must name a file of the user's that no one else can
// write, or ssh isn't started (kSshExitUnsafeConfig).
//
// Lifetime: Koan holds the only write end of the supervisor's stdin pipe, on
// the tunnel's sequence. Destroying the Process closes it, which makes the
// supervisor kill its whole group; so does Koan's exit, even a crash, since
// the kernel closes the pipe. The group then also gets SIGTERM, and SIGKILL
// once the supervisor has exited or after a few seconds, before the
// supervisor is reaped. The supervisor's exit is seen on its exit pipe (or
// stderr), so a member that ignores SIGTERM and keeps stderr open can't keep
// a dead ssh "running".
class SshTunnelPlatformPosix : public SshTunnelPlatform {
 public:
  explicit SshTunnelPlatformPosix(base::FilePath helper_fallback_dir);
  SshTunnelPlatformPosix(const SshTunnelPlatformPosix&) = delete;
  SshTunnelPlatformPosix& operator=(const SshTunnelPlatformPosix&) = delete;
  ~SshTunnelPlatformPosix() override;

  // SshTunnelPlatform:
  std::unique_ptr<Process> Launch(const SshDestination& destination,
                                  uint16_t port,
                                  std::string_view ready_token,
                                  ProcessCallbacks callbacks) override;
  void PickPort(
      std::optional<uint16_t> preferred,
      base::OnceCallback<void(std::optional<uint16_t>)> callback) override;
  void ProbeSocks(uint16_t port,
                  base::OnceCallback<void(bool)> callback) override;

  // Runs `argv` under the supervisor in place of ssh, for tests.
  void set_ssh_argv_for_testing(std::vector<std::string> argv) {
    ssh_argv_for_testing_ = std::move(argv);
  }

 private:
  const base::FilePath helper_fallback_dir_;
  bool deleted_stale_helper_dirs_ = false;
  std::vector<std::string> ssh_argv_for_testing_;
};

// The blocking halves, for tests.
std::optional<uint16_t> PickFreeLoopbackPort(std::optional<uint16_t> preferred);
bool ProbeSocks5(uint16_t port);
// Deletes the askpass folders ("ssh-*", this user's, not links) in `dir`
// last changed before `before`. Blocking.
void DeleteStaleSshHelperDirs(const base::FilePath& dir, base::Time before);
// Why --koan-ssh-config's `path` can't be given to ssh (a sentence for the
// UI), or empty if it can: an absolute path to a regular file (not a link)
// of this user's that no one else can write, in a folder where no one else
// can replace it. Files the config pulls in with Include aren't checked
// (ssh doesn't check them either); the switch is for tests. Blocking.
std::string_view UnsafeSshConfigReason(const base::FilePath& path);

}  // namespace koan::remote

#endif  // KOAN_BROWSER_REMOTE_KOAN_SSH_TUNNEL_PLATFORM_POSIX_H_
