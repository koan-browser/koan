// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_SHELL_SOURCE_CHECK_H_
#define KOAN_BROWSER_KOAN_SHELL_SOURCE_CHECK_H_

#include <sys/stat.h>
#include <sys/types.h>

#include <optional>
#include <string>
#include <string_view>

#include "base/files/file_path.h"
#include "base/memory/ref_counted_memory.h"
#include "base/memory/scoped_refptr.h"

namespace koan {

// The checks --koan-shell-source makes before a folder's code runs as the
// shell (koan_shell_source.h). Every function that touches the disk blocks:
// call it on a thread that may.

// The module the shell's document loads first. A folder without it is not a
// shell build (a mistyped path, `shell/` instead of `shell/out/`).
inline constexpr char kShellEntryModule[] = "webui_browser.js";

// Why a file or folder described by `st` may not be served to a process whose
// effective user is `euid`, or nullopt if it may. It must be the user's own
// and writable by nobody else. Group write is allowed only for the user's
// private group (`private_gid`: a group with no member but the user, the
// default on Fedora and Ubuntu, whose umask is 002), as Debian's OpenSSH
// does for ~/.ssh. In a user namespace `euid` and `st_uid` are both seen
// through the namespace's mapping, so a folder the real user owns passes
// there too.
std::optional<std::string> CheckOwnership(const struct stat& st,
                                          uid_t euid,
                                          std::optional<gid_t> private_gid);

// True if `uid_map` (the text of /proc/self/uid_map) is the initial user
// namespace's identity map: uid 0 there is the real root. Root of any other
// user namespace is an ordinary user outside it.
bool IsInitialUserNamespace(std::string_view uid_map);

// True if the process runs as the real root: effective uid 0, outside any
// user namespace (on Linux; on the Mac, effective uid 0).
bool IsRealRoot();

// The private group of the user `euid` (see CheckOwnership), or nullopt.
std::optional<gid_t> PrivateGroupOf(uid_t euid);

// Why `folder` may not be served as the shell, or nullopt if it may: Koan runs
// as the real root; the folder is missing, not a folder, unreadable, not the
// user's own or writable by others; it has no kShellEntryModule.
std::optional<std::string> CheckShellFolder(const base::FilePath& folder);

// The result of reading one file of a checked folder.
struct ShellFileRead {
  // The file's bytes; null when the folder doesn't have the file.
  scoped_refptr<base::RefCountedMemory> bytes;
  // Why the file may not be served (unreadable, not the user's own, writable
  // by others, not a regular file). Then `bytes` is null too.
  std::optional<std::string> refusal;
};

// Reads `relative` (no "..", not absolute) under `folder`, checking the file
// it opened, so a file swapped after the check is not the one read.
ShellFileRead ReadShellFile(const base::FilePath& folder,
                            const base::FilePath& relative);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SHELL_SOURCE_CHECK_H_
