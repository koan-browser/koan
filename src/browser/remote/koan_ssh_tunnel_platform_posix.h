// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_REMOTE_KOAN_SSH_TUNNEL_PLATFORM_POSIX_H_
#define KOAN_BROWSER_REMOTE_KOAN_SSH_TUNNEL_PLATFORM_POSIX_H_

#include <sys/stat.h>
#include <sys/types.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "koan/browser/remote/koan_ssh_failure.h"
#include "koan/browser/remote/koan_ssh_tunnel.h"

namespace koan::remote {

// The system ssh and the shell for its supervisor: /usr/bin/ssh and /bin/sh,
// never looked up in PATH, and only if each is a trusted system executable
// (IsTrustedSystemExecutableInfo()). Empty if not. Blocking.
base::FilePath ResolveSystemSsh();
base::FilePath ResolveSystemShell();
// The same for /usr/bin/ssh-keygen, which the Flatpak's known_hosts check
// runs (SandboxKnownHostsOption()).
base::FilePath ResolveSystemSshKeygen();

// Whether a file with `info` (stat(), links followed) may be run as the
// system ssh, shell or ssh-keygen:
//   - Everywhere: a regular file, executable by its owner, that neither its
//     group nor others can write.
//   - Outside a Flatpak sandbox (macOS, and Linux without `in_flatpak`):
//     owned by root. On macOS both files are on the read-only, SIP-protected
//     system volume.
//   - Inside one (`in_flatpak`, Linux only): owned by root or by `euid`, and
//     on a read-only mount (`on_read_only_mount`). The runtime's files belong
//     to whoever installed it (the user, for a --user install), so root
//     can't be asked for. What makes them trustworthy is where they are:
//     /usr in the sandbox is a read-only bind mount of the installed
//     runtime, which no process in the sandbox can write, remount or cover
//     (Flatpak gives the sandbox no mount rights and refuses to export
//     anything over /usr). Only the user's own processes outside the
//     sandbox, or root, can change it, and they can change Koan's own
//     binary in /app the same way. A link the app could change (/bin is one,
//     on the sandbox's writable root) is followed, and its target must pass.
// `in_flatpak` comes from IsInFlatpakSandbox(), which a process outside a
// sandbox can't fake without root, so the host keeps the root-only rule.
bool IsTrustedSystemExecutableInfo(const struct stat& info,
                                   bool on_read_only_mount,
                                   bool in_flatpak,
                                   uid_t euid);

// Whether Koan runs inside a Flatpak sandbox: /.flatpak-info, which Flatpak
// bind-mounts read-only into every sandbox, is a regular file. Outside one
// only root could make it (the root directory is root's). Always false on
// macOS. Blocking once, then cached.
bool IsInFlatpakSandbox();
// Whether the sandbox's permissions include the SSH agent socket
// (FlatpakInfoAllowsSshAgent() on /.flatpak-info). False outside a Flatpak.
// Blocking once, then cached.
bool FlatpakAllowsSshAgent();

// Asks the SSH agent at `socket` (a Unix socket path) for its keys
// (SSH2_AGENTC_REQUEST_IDENTITIES, draft-miller-ssh-agent), with a 1 s
// timeout: kNone for an empty path, kUnreachable if nothing answers there,
// kEmpty or kHasKeys by the count in its answer, kUnknown for any other
// answer. Never reads or sends a key. Blocking.
SshAgentState ProbeSshAgent(const base::FilePath& socket);
// The first 9 bytes of an agent's answer to that request: uint32 length,
// byte type (SSH2_AGENT_IDENTITIES_ANSWER), uint32 number of keys. kUnknown
// for any other answer.
SshAgentState ReadSshAgentIdentitiesAnswer(base::span<const uint8_t, 9> answer);

// Whether the file at `path` is still the file the sandbox showed at start:
// false when it was replaced on the host (an editor's new file, ssh-keygen
// -R): a file bind mount then still shows the old inode, whose link count is
// 0. False for a missing file. Blocking.
bool IsReplacedBindMountedFile(const base::FilePath& path);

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
// `known_hosts_file`, if not empty (inside the Flatpak), is Koan's own
// known_hosts: its folder is created 0700 before each launch, and ssh gets
// SandboxKnownHostsOption() with the user's files from the same `ssh -G`
// and, through ssh-keygen -F, whether one of them lists the host. Inside the
// Flatpak the launch also probes the SSH agent ssh will use and checks
// whether ~/.ssh/config or ~/.ssh/known_hosts was replaced since Koan
// started; the process's RefineFailure() uses both
// (RefineSandboxedSshFailure()).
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
  explicit SshTunnelPlatformPosix(
      base::FilePath helper_fallback_dir,
      base::FilePath known_hosts_file = base::FilePath());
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
  const base::FilePath known_hosts_file_;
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
