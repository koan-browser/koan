// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_shell_source_check.h"

#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <stdio.h>
#include <unistd.h>

#include <utility>
#include <vector>

#include "base/compiler_specific.h"
#include "base/files/file.h"
#include "base/files/file_util.h"
#include "base/files/scoped_file.h"
#include "base/posix/eintr_wrapper.h"
#include "base/strings/string_split.h"
#include "build/build_config.h"

namespace koan {

namespace {

// A buffer size for getpwuid_r() and getgrgid_r().
size_t NssBufferSize(int name) {
  const long size = sysconf(name);
  return size > 0 ? static_cast<size_t>(size) : 16384;
}

// Opens `path` for reading without following it into a FIFO's wait: a FIFO
// (or any other non-regular file) is refused after the open.
base::ScopedFD OpenForReading(const base::FilePath& path) {
  return base::ScopedFD(HANDLE_EINTR(
      open(path.value().c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK)));
}

// Why the open file `fd`, called `name` in messages, may not be served.
std::optional<std::string> CheckOpenFile(int fd, const std::string& name) {
  struct stat st;
  if (fstat(fd, &st) != 0) {
    return name + " cannot be read";
  }
  if (!S_ISREG(st.st_mode)) {
    return name + " is not a regular file";
  }
  const uid_t euid = geteuid();
  if (std::optional<std::string> why =
          CheckOwnership(st, euid, PrivateGroupOf(euid))) {
    return name + " " + *why;
  }
  return std::nullopt;
}

}  // namespace

std::optional<std::string> CheckOwnership(const struct stat& st,
                                          uid_t euid,
                                          std::optional<gid_t> private_gid) {
  if (st.st_uid != euid) {
    return "is not owned by you";
  }
  if (st.st_mode & S_IWOTH) {
    return "is writable by other users";
  }
  if ((st.st_mode & S_IWGRP) && st.st_gid != private_gid) {
    return "is writable by its group";
  }
  return std::nullopt;
}

bool IsInitialUserNamespace(std::string_view uid_map) {
  // The initial namespace maps every uid to itself: one line, "0 0 4294967295".
  std::vector<std::string_view> lines = base::SplitStringPiece(
      uid_map, "\n", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
  if (lines.size() != 1) {
    return false;
  }
  std::vector<std::string_view> fields = base::SplitStringPiece(
      lines[0], " \t", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
  return fields.size() == 3 && fields[0] == "0" && fields[1] == "0" &&
         fields[2] == "4294967295";
}

bool IsRealRoot() {
  if (geteuid() != 0) {
    return false;
  }
#if BUILDFLAG(IS_LINUX) || BUILDFLAG(IS_CHROMEOS)
  std::string uid_map;
  if (base::ReadFileToString(base::FilePath("/proc/self/uid_map"), &uid_map)) {
    return IsInitialUserNamespace(uid_map);
  }
  // No /proc: assume the worst.
#endif
  return true;
}

std::optional<gid_t> PrivateGroupOf(uid_t euid) {
  struct passwd pwd;
  struct passwd* user = nullptr;
  std::vector<char> pwd_buffer(NssBufferSize(_SC_GETPW_R_SIZE_MAX));
  if (getpwuid_r(euid, &pwd, pwd_buffer.data(), pwd_buffer.size(), &user) !=
          0 ||
      !user) {
    return std::nullopt;
  }
  struct group grp;
  struct group* group = nullptr;
  std::vector<char> grp_buffer(NssBufferSize(_SC_GETGR_R_SIZE_MAX));
  if (getgrgid_r(user->pw_gid, &grp, grp_buffer.data(), grp_buffer.size(),
                 &group) != 0 ||
      !group) {
    return std::nullopt;
  }
  // The user's primary group, with nobody else listed in it. (On the Mac the
  // primary group is "staff", shared by every user: it never passes, and the
  // Mac's umask is 022 anyway.)
  const std::string_view name(user->pw_name);
  // SAFETY: gr_mem is a null-terminated array of C strings (getgrgid_r(3)).
  for (char** member = group->gr_mem; member && *member;) {
    if (std::string_view(*member) != name) {
      return std::nullopt;
    }
    UNSAFE_BUFFERS(++member);
  }
  return user->pw_gid;
}

std::optional<std::string> CheckShellFolder(const base::FilePath& folder) {
  if (IsRealRoot()) {
    return "Koan is running as root";
  }
  struct stat st;
  if (stat(folder.value().c_str(), &st) != 0) {
    return errno == ENOENT ? "the folder does not exist"
                           : "the folder cannot be read";
  }
  if (!S_ISDIR(st.st_mode)) {
    return "it is not a folder";
  }
  const uid_t euid = geteuid();
  if (std::optional<std::string> why =
          CheckOwnership(st, euid, PrivateGroupOf(euid))) {
    return "the folder " + *why;
  }
  if (access(folder.value().c_str(), R_OK | X_OK) != 0) {
    return "the folder cannot be read";
  }
  base::ScopedFD entry = OpenForReading(folder.Append(kShellEntryModule));
  if (!entry.is_valid()) {
    return errno == ENOENT
               ? std::string("the folder has no ") + kShellEntryModule +
                     " (is it the shell's out folder?)"
               : std::string(kShellEntryModule) + " cannot be read";
  }
  return CheckOpenFile(entry.get(), kShellEntryModule);
}

ShellFileRead ReadShellFile(const base::FilePath& folder,
                            const base::FilePath& relative) {
  ShellFileRead result;
  const std::string name = relative.AsUTF8Unsafe();
  base::ScopedFD fd = OpenForReading(folder.Append(relative));
  if (!fd.is_valid()) {
    // A file the folder doesn't have comes from the binary (generated Mojo
    // bindings, strings). One it has but can't read is an error.
    if (errno != ENOENT && errno != ENOTDIR) {
      result.refusal = name + " cannot be read";
    }
    return result;
  }
  if (std::optional<std::string> why = CheckOpenFile(fd.get(), name)) {
    result.refusal = std::move(why);
    return result;
  }
  FILE* stream = base::FileToFILE(base::File(std::move(fd)), "rb");
  if (!stream) {
    result.refusal = name + " cannot be read";
    return result;
  }
  std::string bytes;
  const bool read = base::ReadStreamToString(stream, &bytes);
  base::CloseFile(stream);
  if (!read) {
    result.refusal = name + " cannot be read";
    return result;
  }
  result.bytes = base::MakeRefCounted<base::RefCountedString>(std::move(bytes));
  return result;
}

}  // namespace koan
