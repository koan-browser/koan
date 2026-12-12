// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_REMOTE_KOAN_SSH_FLATPAK_H_
#define KOAN_BROWSER_REMOTE_KOAN_SSH_FLATPAK_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"

// What a tunnel inside Koan's Linux Flatpak needs that the host doesn't: the
// sandbox's permissions as /.flatpak-info lists them, and the known_hosts
// files ssh reads and writes there. Pure; the platform
// (koan_ssh_tunnel_platform_posix.cc) does the reading. Design and the
// sandbox's facts: .agents/notes/features/remote-profiles.md, "Flatpak".
namespace koan::remote {

// Whether the [Context] of `flatpak_info` (the text of /.flatpak-info, which
// Flatpak writes for every sandbox and the app can't change) lists the
// ssh-auth socket among its sockets: the manifest's --socket=ssh-auth, or an
// override. Without it Flatpak shows the sandbox no SSH agent, and Koan
// offers no tunnels there.
bool FlatpakInfoAllowsSshAgent(std::string_view flatpak_info);

// From `ssh -G` output (`dump`, readconf.c dump_client_config()):
//
// A known_hosts list (`key` "userknownhostsfile" or "globalknownhostsfile"),
// tilde- and token-expanded by ssh: nullopt if the dump has no such line,
// empty for "none". ssh prints the paths separated by single spaces, so a
// path with a space in it comes out in pieces; a piece that doesn't start
// with '/' is joined to the one before it (a single space), which is right
// for every absolute path without another space-slash in it. Pieces that
// still don't make an absolute path make the whole list nullopt.
std::optional<std::vector<std::string>> KnownHostsFilesFromDump(
    std::string_view dump,
    std::string_view key);

// Whether a UserKnownHostsFile list keeps no keys: empty ("none") or only
// /dev/null, which people set for hosts whose keys they don't want kept
// (throwaway machines). Koan then adds no file of its own.
bool KeepsNoKnownHosts(const std::vector<std::string>& user_files);

// What `ssh-keygen -F <name> -f <file>` said about a file: listed (exit 0,
// which counts @revoked and @cert-authority lines too), not listed (1), or
// unknown for anything else (255 for a file it can't read, no exit status
// for a launch failure, a timeout or a signal: `exit_code` nullopt). Koan
// treats kUnknown like kListed, so the user's files decide alone.
enum class KnownHostsLookup { kListed, kNotListed, kUnknown };
KnownHostsLookup KnownHostsLookupFromKeygenExit(std::optional<int> exit_code);
// The name ssh looks the host's key up by (sshconnect.c
// get_hostfile_hostname_ipaddr()): the HostKeyAlias if there is one, else the
// HostName, as "[name]:port" when the port isn't 22. Empty if the dump has no
// hostname.
std::string KnownHostsNameFromDump(std::string_view dump);
// The IdentityAgent value as printed ("SSH_AUTH_SOCK", "none", a path, or a
// "$VARIABLE"), or empty if the config sets none (ssh then uses
// SSH_AUTH_SOCK).
std::string IdentityAgentFromDump(std::string_view dump);

// `path` as one word of an ssh config value: in double quotes, with '%'
// doubled (ssh expands %-tokens in known_hosts paths). Nullopt for a path ssh
// can't be given that way: empty, relative, or with a double quote, a
// backslash, a control character or "${" (ssh would expand an environment
// variable there) in it.
std::optional<std::string> QuoteSshConfigPath(std::string_view path);

// The "-o" value that makes ssh, inside the Flatpak, write a key the user
// trusts in Koan's dialog to `koan_file` (Koan's own known_hosts in its
// folder: the sandbox shows the user's ~/.ssh/known_hosts read-only) and
// still check the user's files:
//   - `user_files_know_host` (one of `user_files` lists the host under its
//     known-hosts name): "UserKnownHostsFile=<user_files>". The user's files
//     decide alone, so a different key fails closed even if Koan's file
//     holds an older or other one: ssh accepts a key that any file it reads
//     lists, so Koan's file must not be read then.
//   - else "UserKnownHostsFile=<koan_file> <user_files>": ssh reads both
//     (none of the user's lists the host, so only Koan's can) and writes
//     new keys to the first.
// Every path is quoted (QuoteSshConfigPath()); nullopt if one can't be, or
// if `user_files_know_host` and `user_files` is empty.
std::optional<std::string> SandboxKnownHostsOption(
    const base::FilePath& koan_file,
    const std::vector<std::string>& user_files,
    bool user_files_know_host);

}  // namespace koan::remote

#endif  // KOAN_BROWSER_REMOTE_KOAN_SSH_FLATPAK_H_
