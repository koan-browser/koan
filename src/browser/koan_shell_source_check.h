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
#include "base/memory/ref_counted.h"
#include "base/memory/ref_counted_memory.h"
#include "base/memory/scoped_refptr.h"
#include "base/synchronization/lock.h"
#include "base/thread_annotations.h"

namespace koan {

// The checks --koan-shell-source makes before a folder's code runs as the
// shell (koan_shell_source.h). Every function that touches the disk blocks:
// call it on a thread that may.

// The module the shell's document loads first. A folder without it is not a
// shell build (a mistyped path, `shell/` instead of `shell/out/`).
inline constexpr char kShellEntryModule[] = "webui_browser.js";

// Why a file or folder described by `st` may not be served to a process whose
// effective user is `euid`, or nullopt if it may. It must be owned by the user
// or by root, and writable by neither its group nor other users. Group write
// is refused even for a user private group: whether any other account has
// that group as its primary group can't be known reliably (NSS enumeration is
// off for LDAP and sssd). In a user namespace `euid` and `st_uid` are both
// seen through the namespace's mapping, so a folder the real user owns passes
// there too, and one the real root owns shows as the overflow uid (refused).
// The message says how to fix it.
std::optional<std::string> CheckOwnership(const struct stat& st, uid_t euid);

// True if `uid_map` (the text of /proc/self/uid_map) is the initial user
// namespace's identity map: uid 0 there is the real root. Root of any other
// user namespace is an ordinary user outside it.
bool IsInitialUserNamespace(std::string_view uid_map);

// Why this process may not serve a folder because of who it runs as, or
// nullopt: the effective uid is 0 outside any user namespace (on Linux; on the
// Mac, effective uid 0). Computed once: the process's user doesn't change.
std::optional<std::string> RootRefusal();

// Why `folder` may not be served as the shell, or nullopt if it may: Koan runs
// as the real root; the folder is missing, not a folder, unreadable, not the
// user's own or root's, or writable by others; it has no kShellEntryModule.
std::optional<std::string> CheckShellFolder(const base::FilePath& folder);

// The result of reading one file of a checked folder.
struct ShellFileRead {
  ShellFileRead();
  ShellFileRead(ShellFileRead&&);
  ShellFileRead& operator=(ShellFileRead&&);
  ~ShellFileRead();

  // The file's bytes; null when the folder doesn't have the file.
  scoped_refptr<base::RefCountedMemory> bytes;
  // Why the file may not be served (unreadable, not the user's own or root's,
  // writable by others, not a regular file). Then `bytes` is null too.
  std::optional<std::string> refusal;
};

// Reads `relative` (no "..", not absolute) under `folder`, checking the file
// it opened, so a file swapped after the check is not the one read.
ShellFileRead ReadShellFile(const base::FilePath& folder,
                            const base::FilePath& relative);

// One load of the shell page in one window (a WebUIBrowserUI). Every request of
// the load checks the folder again, then the file. The first refusal holds for
// the rest of this load, so a refused folder can't fill in part of the page;
// the next load (a shell reload, a new window) starts over, so a folder that
// was briefly missing while a build rewrote it is picked up again.
// Thread-safe: requests run on worker threads.
class ShellSourceLoad : public base::RefCountedThreadSafe<ShellSourceLoad> {
 public:
  explicit ShellSourceLoad(base::FilePath folder);
  ShellSourceLoad(const ShellSourceLoad&) = delete;
  ShellSourceLoad& operator=(const ShellSourceLoad&) = delete;

  const base::FilePath& folder() const { return folder_; }

  // Blocks. The folder's copy of `relative`, or null bytes when the folder
  // doesn't have it, the path leaves the folder, or this load was refused.
  // `refusal` is set only by the call that refused this load.
  ShellFileRead Read(const base::FilePath& relative);

  // Refuses this load for `reason` (a check made elsewhere). False if it
  // already was.
  bool Refuse(std::string reason);

  // Why this load was refused, or nullopt while the folder is served.
  std::optional<std::string> refusal() const;

  // True when this load was refused after at least one file had already been
  // served from the folder (leaving a mixed shell until reloaded).
  bool refused_mid_load() const;

 private:
  friend class base::RefCountedThreadSafe<ShellSourceLoad>;
  ~ShellSourceLoad();

  const base::FilePath folder_;
  mutable base::Lock lock_;
  std::optional<std::string> refusal_ GUARDED_BY(lock_);
  bool served_from_folder_ GUARDED_BY(lock_) = false;
  bool refused_mid_load_ GUARDED_BY(lock_) = false;
};

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SHELL_SOURCE_CHECK_H_
