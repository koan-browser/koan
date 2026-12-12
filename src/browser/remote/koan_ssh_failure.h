// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_REMOTE_KOAN_SSH_FAILURE_H_
#define KOAN_BROWSER_REMOTE_KOAN_SSH_FAILURE_H_

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// What a tunnel's ssh printed: whether Koan's own SOCKS forward is listening,
// and why ssh ended (OpenSSH's messages and its exit status;
// .agents/notes/upstream/remote-spaces.md lists where each comes from). Pure.
namespace koan::remote {

enum class SshFailure {
  kNone,
  // No usable ssh (or /bin/sh) on this machine.
  kSshNotFound,
  // Koan couldn't start ssh: its temporary folder, a pipe or the launch itself
  // failed (a full disk, no file descriptors left). Retried.
  kLaunchFailed,
  // Koan found no folder its sign-in helper (SSH_ASKPASS) can run from: the
  // temporary folder and the fallback in the profile are both mounted noexec.
  // ssh isn't started, since a helper that can't run makes it send an empty
  // password. Never retried.
  kNoHelperDir,
  // ssh rejected one of the options Koan passes: older than OpenSSH 8.7.
  kSshTooOld,
  // ssh rejected the user's config or the destination.
  kBadConfig,
  // The host name didn't resolve.
  kHostNotFound,
  // The host didn't answer: refused, timed out, no route, network down.
  kHostUnreachable,
  // The server refused every key / password.
  kAuthFailed,
  // The host's key differs from known_hosts: possibly an attack. Never retried.
  kHostKeyChanged,
  // The host's key couldn't be verified: the user said no, or strict checking
  // has no key for it. Never retried.
  kHostKeyNotVerified,
  // ssh couldn't listen on the SOCKS port: it was taken between Koan picking
  // it and ssh binding it.
  kPortInUse,
  // ssh can't listen on 127.0.0.1 at all: the user's config limits this host
  // to IPv6 ("AddressFamily inet6"), which applies to forwards too. Koan
  // can't override it without changing how the host itself is reached.
  // Never retried.
  kIpv6Only,
  // An established connection died (keepalive timeout, closed by the server).
  kConnectionLost,
  // The user cancelled a prompt (password, passphrase, code).
  kCancelled,
  // ssh neither connected nor failed within SshTunnel::kConfirmTimeout (not
  // counting the time a prompt that needs an answer was open). Before ssh's
  // "Authenticated to", the network or the server stalled (DNS after a
  // network change, a captive portal, a server stuck in key exchange): the
  // tunnel retries it with the backoff (SshTunnel, not
  // IsRetryableSshFailure()). After it, ssh never printed the lines that
  // prove the tunnel is its own: never retried.
  kNotConfirmed,
  // The ProxyCommand's program wasn't found: the shell's "not found" line,
  // naming that program, came right before ssh's "connection closed"
  // (RefineProxyCommandFailure()). Outside the Flatpak it is retried like
  // an unreachable host (the program may be installed meanwhile); inside it
  // the program isn't in Koan's runtime, and it isn't retried
  // (SshTunnelPlatform::Process::IsRetryable()).
  kProxyCommandNotFound,
  // Inside the Flatpak only (RefineSandboxedSshFailure()): the sign-in was
  // refused with public keys allowed, and the cause is the sandbox's: Koan's
  // ssh can use only keys an SSH agent holds there, never a key file. Never
  // retried.
  //   kNoSshAgent: no agent is reachable from the sandbox (no SSH_AUTH_SOCK
  //   when Koan started, or the agent behind its socket has stopped).
  kNoSshAgent,
  //   kSshAgentEmpty: the agent holds no keys.
  kSshAgentEmpty,
  //   kKeyFileUnreadable: ssh said a key file the config names can't be read.
  kKeyFileUnreadable,
  //   kSshAgentKeysRefused: the server refused every key the agent holds.
  kSshAgentKeysRefused,
  // Inside the Flatpak only: ~/.ssh/config or ~/.ssh/known_hosts was replaced
  // by a new file after Koan started, and the sandbox still shows the old one
  // (a file bind mount keeps the old inode). Koan then starts no ssh at all
  // (kSshExitFilesReplaced): the old copy could trust a key the user has
  // removed. Restarting Koan fixes it. Never retried.
  kSshFilesReplaced,
  // Anything else.
  kUnknown,
};

// What the SSH agent ssh will use holds, as far as Koan can tell before it
// starts ssh (ProbeSshAgent() in koan_ssh_tunnel_platform_posix.h).
enum class SshAgentState {
  // Not probed, or the agent's answer wasn't understood.
  kUnknown,
  // No agent: no SSH_AUTH_SOCK (and no IdentityAgent), or "IdentityAgent
  // none".
  kNone,
  // A socket is named but nothing answers there.
  kUnreachable,
  // The agent answers and holds no keys.
  kEmpty,
  // The agent holds at least one key.
  kHasKeys,
};

// Inside the Flatpak, a failure ClassifySshExit() gave, made precise with
// what Koan knows of the sandbox: `agent` (the probe before ssh started).
// kAuthFailed with "publickey" among the methods the server allows becomes
// kKeyFileUnreadable (ssh's "no such identity" line came just before), else
// kNoSshAgent, kSshAgentEmpty or kSshAgentKeysRefused by `agent` (kUnknown
// keeps kAuthFailed). Everything else is unchanged: a host key failure in
// particular is always reported as itself. The text it reads is ssh's last
// two lines, as ClassifySshExit() does: what it changes is only the words
// the user sees and whether the tunnel retries.
SshFailure RefineSandboxedSshFailure(SshFailure failure,
                                     const std::vector<std::string>& lines,
                                     SshAgentState agent);

// kHostUnreachable becomes kProxyCommandNotFound when ssh's closed-connection
// lines are last and the line just before them is the shell's own "not
// found" line for `program` (ProxyCommandProgramFromDump()): bash and dash
// ("<shell>: line 1: exec: <program>: not found", "<shell>: line 1:
// <program>: No such file or directory") and zsh ("zsh:1: command not
// found: <program>", "zsh:1: no such file or directory: <program>"). A line
// that names anything else (a ProxyCommand such as `nc -U <socket>` that
// ran and found no socket) keeps kHostUnreachable, which is retried.
// Everything else, and an empty `program`, is unchanged.
SshFailure RefineProxyCommandFailure(SshFailure failure,
                                     const std::vector<std::string>& lines,
                                     std::string_view program);

// For kHostKeyChanged inside the Flatpak: which known_hosts file holds the
// key ssh compared the host's against, as far as Koan can tell from its own
// check before ssh started (ssh-keygen -F).
struct SshSavedHostKey {
  enum class Where {
    // Not known (outside the Flatpak, no check, or none of the files Koan
    // checked lists the host: a file it doesn't know of does).
    kUnknown,
    // Koan's own known_hosts, where a key the user trusted in Koan's dialog
    // went. Koan offers to forget it (`name`).
    kKoanFile,
    // One of the user's own files (`file`), which Koan never changes.
    kUserFile,
  };
  Where where = Where::kUnknown;
  // kUserFile: that file's path.
  std::string file;
  // kKoanFile: the name ssh looks the host's key up by
  // (KnownHostsNameFromDump()), for ssh-keygen -R.
  std::string name;
};

// The exit codes a tunnel's platform reports when ssh never ran: 127 is the
// shell's own "not found"; the others are negative, so never a process's.
inline constexpr int kSshExitNotFound = 127;
inline constexpr int kSshExitLaunchFailed = -2;
inline constexpr int kSshExitNoHelperDir = -3;
// --koan-ssh-config names a file Koan won't give ssh (kBadConfig).
inline constexpr int kSshExitUnsafeConfig = -4;
// Inside the Flatpak, ~/.ssh/config or ~/.ssh/known_hosts was replaced since
// Koan started (kSshFilesReplaced).
inline constexpr int kSshExitFilesReplaced = -5;

// Whether the tunnel tries again by itself after `failure`. kNotConfirmed is
// false here: the tunnel retries it only before authentication.
bool IsRetryableSshFailure(SshFailure failure);

// The reason for an exit of ssh (through the supervisor) with `exit_code`
// (-1: the supervisor was killed by a signal; 128 + N: ssh was; or one of
// the kSshExit* codes above), given its
// last stderr lines, and whether this run had reached "connected".
//
// The server's text shares ssh's stderr: its pre-authentication banner
// (sshconnect2.c input_userauth_banner(), printed as sent, line breaks and
// all) and, through logit(), keyboard-interactive instructions and disconnect
// reasons. A ProxyJump's ssh prints its host's banner there too. So a line
// anywhere in the output proves nothing. What the server can't forge is the
// position of ssh's own last message: ssh prints its fatal()/exit reason last
// and then exits, so a run is classified by its last line only (and, for a
// host key or a disconnect, the line just before it, which ssh prints right
// before). A run that reached "connected" had its host key and login
// accepted, so it is always kConnectionLost; one that ssh didn't end itself
// (killed by a signal) printed no reason, and its last line could be the
// banner's, so it is kUnknown.
SshFailure ClassifySshExit(const std::vector<std::string>& stderr_lines,
                           int exit_code,
                           bool was_connected);

// ssh's line about the failure, for the UI's details: its last line (or for a
// disconnect, the server's reason just before it). Untrusted text (it can
// quote the server), already sanitized by AddSshStderrLine().
std::string SshFailureDetail(const std::vector<std::string>& stderr_lines);

// Appends `line` to `lines`, keeping the last kMaxSshStderrLines, each cut to
// kMaxSshStderrLineLength bytes and with control characters replaced. ssh's
// debug and verbose chatter (IsSshChatterLine()) is dropped, so it can't push
// the errors out or become the failure's detail.
inline constexpr size_t kMaxSshStderrLines = 40;
inline constexpr size_t kMaxSshStderrLineLength = 512;
void AddSshStderrLine(std::vector<std::string>& lines, std::string_view line);

// Whether `line` is one of the debug1-3 lines (or the verbose-level notes)
// that ssh prints only because Koan runs it at LogLevel=DEBUG1. They can quote
// paths, commands from the user's config and the server's text, so Koan never
// keeps them.
bool IsSshChatterLine(std::string_view line);

// What a stderr line says about Koan's -D listener on 127.0.0.1:`port`.
// ssh sets up its forwards right after authenticating, one by one, and only
// then enters its session (ssh.c ssh_session2(), channels.c
// channel_setup_fwd_listener_tcpip(), clientloop.c client_loop()):
//   Authenticated to <host> ([<address>]:<port>) using "<method>".
//                                                            kAuthenticated
//   debug1: Local forwarding listening on 127.0.0.1 port <port>.   kBinding
//   bind [127.0.0.1]:<port>: Address already in use                kFailed
//   ... (the user's own forwards) ...
//   koan-ssh-ready <ready_token>                                   kReady
// kBinding is printed just before bind(), so only kReady after it, with no
// kFailed between, means the port is ssh's. kReady is the LocalCommand's
// line (koan_ssh_command.h), with a token the server never sees. With
// "AddressFamily inet6" ssh can't even look up 127.0.0.1 (kUnsupported: no
// kBinding, and no other port would help).
//
// The server's banner and keyboard-interactive text (and a ProxyCommand's
// stderr) reach the same stderr unprefixed, so they can contain any of these
// lines. They all come before ssh's own kAuthenticated (sshconnect2.c
// ssh_userauth2() prints it once authentication is over, and after that the
// server's text only appears behind a prefix such as "debug1: Remote: "), so
// the tunnel ignores every forward line before kAuthenticated. A banner can
// forge kAuthenticated and kBinding too, but not kReady, which ssh prints
// only after the real forwards (and their errors).
enum class SshForwardLine {
  kOther,
  kAuthenticated,
  kBinding,
  kFailed,
  kUnsupported,
  kReady,
};
SshForwardLine ReadSshForwardLine(std::string_view line,
                                  uint16_t port,
                                  std::string_view ready_token);

// A debug name for logs and tests (never ssh's text).
std::string_view SshFailureName(SshFailure failure);

}  // namespace koan::remote

#endif  // KOAN_BROWSER_REMOTE_KOAN_SSH_FAILURE_H_
