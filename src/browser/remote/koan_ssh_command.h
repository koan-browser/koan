// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_REMOTE_KOAN_SSH_COMMAND_H_
#define KOAN_BROWSER_REMOTE_KOAN_SSH_COMMAND_H_

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/environment.h"
#include "base/files/file_path.h"

// What Koan runs for a remote Space: the system ssh as a SOCKS tunnel, under a
// small /bin/sh supervisor that ends the tunnel when Koan goes away.
// .agents/notes/upstream/remote-spaces.md has the OpenSSH facts behind every
// option. Pure.
namespace koan::remote {

// Where to connect: a Host alias of the user's config or a host name or IP
// address (ssh applies the config to both), with an optional user and port.
struct SshDestination {
  std::string user;              // Empty: the config's User, or the local user.
  std::string host;              // An IPv6 literal is kept without brackets.
  std::optional<uint16_t> port;  // Empty: the config's Port, or 22.

  bool operator==(const SshDestination&) const = default;
};

// Whether `host` can be given to ssh as a destination host, and never be read
// as an option or a URI: [A-Za-z0-9._-] not starting with '-' or '.', at most
// 253 characters, or an IPv6 literal ([0-9A-Fa-f:.], at least one ':').
// Stricter than OpenSSH's own valid_hostname() (ssh.c).
bool IsValidSshHost(std::string_view host);
// The same for a user name: [A-Za-z0-9._+-] not starting with '-', at most 64
// characters. Stricter than valid_ruser() (ssh.c).
bool IsValidSshUser(std::string_view user);

// "host", "user@host", "host:port", "user@host:port", "[v6]" or
// "user@[v6]:port", the user's own text or a config alias. Surrounding
// whitespace is ignored; anything else invalid (an option, spaces, control
// characters, shell metacharacters, a bad port) gives nullopt.
std::optional<SshDestination> ParseSshDestination(std::string_view text);
// The text ParseSshDestination() reads back, for saving a Space's host.
std::string SshDestinationToString(const SshDestination& destination);

// --koan-ssh-config=<absolute path>: ssh reads that file instead of the user's
// ~/.ssh/config (`ssh -F`), so a test can use its own keys, known hosts and
// no agent (ssh finds ~/.ssh through the passwd entry, not $HOME). Anyone who
// can pass Koan a switch can already run code as the user, but the file must
// still be the user's and writable by no one else (UnsafeSshConfigReason()),
// or the tunnel doesn't start.
inline constexpr char kSshConfigSwitch[] = "koan-ssh-config";

// The keepalive the tunnel asks for: a dead link is noticed within
// interval * count.
inline constexpr int kSshServerAliveIntervalSeconds = 10;
inline constexpr int kSshServerAliveCountMax = 3;
inline constexpr int kSshConnectTimeoutSeconds = 15;

// The line ssh prints once its forwards are set up: kSshReadyLinePrefix and
// the attempt's random token. Koan's LocalCommand prints it, which ssh runs
// after setting up the forwards and before its session (ssh.c
// ssh_session2()). The server never learns the token, so unlike ssh's debug
// lines its banner can't forge this one.
inline constexpr char kSshReadyLinePrefix[] = "koan-ssh-ready ";
// A token: 16 to 64 lowercase hex digits (a shell word that needs no quoting).
bool IsValidSshReadyToken(std::string_view token);
// A fresh random token.
std::string NewSshReadyToken();

// ssh's arguments (argv[0] is `ssh`) for a SOCKS5 tunnel on 127.0.0.1:`port`:
// no remote command, no tty, no connection sharing, no forking, keepalives,
// and the ready line with `ready_token` once the forward is set up.
// Everything else comes from the user's own config, keys and agent (but the
// config's LocalCommand is replaced by Koan's). `destination` must be valid;
// its host comes after "--", so it can never be an option.
std::vector<std::string> BuildSshTunnelArgv(const base::FilePath& ssh,
                                            const SshDestination& destination,
                                            uint16_t port,
                                            std::string_view ready_token);

// `ssh -G` with the tunnel's `ssh_argv` (BuildSshTunnelArgv(), plus any -F):
// ssh prints the options that would apply to the host, its config's Match
// and Host blocks evaluated, and exits without connecting.
std::vector<std::string> SshConfigQueryArgv(
    const std::vector<std::string>& ssh_argv);
// Whether the `ssh -G` output `dump` sets a StrictHostKeyChecking under which
// ssh would add an unknown host key by itself ("accept-new", "no"/"off",
// printed as "false"), or none at all. Not for "yes" (printed as "true",
// stricter than a prompt: an unknown key fails) or "ask".
bool ShouldForceHostKeyPrompt(std::string_view dump);
// The program the `ssh -G` output `dump`'s ProxyCommand runs: the command's
// first word, as the shell that runs it ("exec <command>") looks it up, one
// pair of quotes around it removed. Empty for no ProxyCommand ("none"),
// which includes a ProxyJump: ssh runs the jump's ssh itself.
std::string ProxyCommandProgramFromDump(std::string_view dump);
// Adds "-o StrictHostKeyChecking=ask" to the tunnel's `ssh_argv`; a command
// line option wins over the config files.
void ForceHostKeyPrompt(std::vector<std::string>& ssh_argv);

// The supervisor's argv: `sh` -c <script> koan-ssh-tunnel <ssh_argv...>. It
// must be launched in a process group of its own, with stdin a pipe whose
// only writer is Koan, and fd 4 the write end of a pipe that Koan reads (its
// "exit pipe"). The script runs ssh in the foreground and a watcher in the
// background; when the stdin pipe closes (Koan stopped the tunnel, quit or
// crashed), the watcher kills the whole group: ssh and any askpass helper,
// with SIGKILL after kSshKillGraceSeconds. When ssh exits by itself, the
// script kills the group too and exits with ssh's status. Only the script
// itself keeps fd 4, so the exit pipe closes exactly when it exits, even if
// a member of the group that ignores SIGTERM still holds stderr.
inline constexpr int kSshKillGraceSeconds = 3;
std::vector<std::string> BuildSupervisedArgv(
    const base::FilePath& sh,
    const std::vector<std::string>& ssh_argv);

// The supervisor script itself (for tests and the design note).
std::string_view SshSupervisorScript();

// The PATH ssh gets when Koan has none, and the directories appended to it
// (Homebrew's on Apple Silicon and Intel) for a ProxyCommand's tools.
inline constexpr char kSshDefaultPath[] = "/usr/bin:/bin:/usr/sbin:/sbin";
inline constexpr std::array<std::string_view, 2> kSshExtraPathDirs = {
    "/opt/homebrew/bin", "/usr/local/bin"};

// The environment changes for ssh, given Koan's `current` one, which is
// inherited (SSH_AUTH_SOCK, HOME): the askpass helper, forced even without a
// display (SSH_ASKPASS_REQUIRE=force, OpenSSH 8.4+); PATH with
// kSshExtraPathDirs after the rest; and LC_CTYPE=UTF-8 when no locale is set.
// An empty value unsets a variable (base::LaunchOptions::environment).
base::EnvironmentMap BuildSshEnvironment(const base::FilePath& askpass_helper,
                                         base::Environment& current);

}  // namespace koan::remote

#endif  // KOAN_BROWSER_REMOTE_KOAN_SSH_COMMAND_H_
