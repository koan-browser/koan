// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_shell_source_check.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

#include <utility>
#include <vector>

#include "base/files/file.h"
#include "base/files/file_util.h"
#include "base/files/scoped_file.h"
#include "base/no_destructor.h"
#include "base/posix/eintr_wrapper.h"
#include "base/posix/safe_strerror.h"
#include "base/strings/string_split.h"
#include "base/strings/stringprintf.h"
#include "build/build_config.h"

namespace koan {

namespace {

// Opens `path` for reading without following it into a FIFO's wait: a FIFO
// (or any other non-regular file) is refused after the open.
base::ScopedFD OpenForReading(const base::FilePath& path) {
  return base::ScopedFD(HANDLE_EINTR(
      open(path.value().c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK)));
}

// " (Permission denied)" for the last error.
std::string Because(int error) {
  return " (" + base::safe_strerror(error) + ")";
}

// Why the open file `fd`, called `name` in messages, may not be served.
std::optional<std::string> CheckOpenFile(int fd, const std::string& name) {
  struct stat st;
  if (fstat(fd, &st) != 0) {
    const int error = errno;
    return name + " cannot be read" + Because(error);
  }
  if (!S_ISREG(st.st_mode)) {
    return name + " is not a regular file";
  }
  if (std::optional<std::string> why = CheckOwnership(st, geteuid())) {
    return name + " " + *why;
  }
  return std::nullopt;
}

std::optional<std::string> ComputeRootRefusal() {
  if (geteuid() != 0) {
    return std::nullopt;
  }
#if BUILDFLAG(IS_LINUX) || BUILDFLAG(IS_CHROMEOS)
  std::string uid_map;
  if (!base::ReadFileToString(base::FilePath("/proc/self/uid_map"), &uid_map)) {
    return "Koan runs as uid 0 and /proc/self/uid_map can't be read, so it "
           "may be the real root";
  }
  if (!IsInitialUserNamespace(uid_map)) {
    return std::nullopt;  // Root of a user namespace: an ordinary user.
  }
#endif
  return "Koan is running as root (start it as your own user)";
}

}  // namespace

std::optional<std::string> CheckOwnership(const struct stat& st, uid_t euid) {
  const unsigned mode = st.st_mode & 07777;
  if (st.st_uid != euid && st.st_uid != 0) {
    return base::StringPrintf(
        "is owned by uid %u, not by you (uid %u) or root (copy the build "
        "into a folder you own)",
        static_cast<unsigned>(st.st_uid), static_cast<unsigned>(euid));
  }
  if (st.st_mode & S_IWOTH) {
    return base::StringPrintf(
        "is writable by other users (mode %04o; run chmod go-w on it)", mode);
  }
  if (st.st_mode & S_IWGRP) {
    return base::StringPrintf(
        "is writable by its group (mode %04o; run chmod g-w on it)", mode);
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

std::optional<std::string> RootRefusal() {
  static const base::NoDestructor<std::optional<std::string>> refusal(
      ComputeRootRefusal());
  return *refusal;
}

std::optional<std::string> CheckShellFolder(const base::FilePath& folder) {
  if (std::optional<std::string> why = RootRefusal()) {
    return why;
  }
  struct stat st;
  if (stat(folder.value().c_str(), &st) != 0) {
    const int error = errno;
    if (error == ENOENT) {
      return "the folder does not exist (is the shell built, and is the "
             "folder visible inside any sandbox Koan runs in?)";
    }
    return "the folder cannot be read" + Because(error);
  }
  if (!S_ISDIR(st.st_mode)) {
    return "it is not a folder";
  }
  if (std::optional<std::string> why = CheckOwnership(st, geteuid())) {
    return "the folder " + *why;
  }
  if (access(folder.value().c_str(), R_OK | X_OK) != 0) {
    const int error = errno;
    return "the folder cannot be read" + Because(error);
  }
  base::ScopedFD entry = OpenForReading(folder.Append(kShellEntryModule));
  if (!entry.is_valid()) {
    const int error = errno;
    if (error == ENOENT) {
      return std::string("the folder has no ") + kShellEntryModule +
             " (is it the shell's out folder?)";
    }
    return std::string(kShellEntryModule) + " cannot be read" + Because(error);
  }
  return CheckOpenFile(entry.get(), kShellEntryModule);
}

ShellFileRead::ShellFileRead() = default;
ShellFileRead::ShellFileRead(ShellFileRead&&) = default;
ShellFileRead& ShellFileRead::operator=(ShellFileRead&&) = default;
ShellFileRead::~ShellFileRead() = default;

ShellFileRead ReadShellFile(const base::FilePath& folder,
                            const base::FilePath& relative) {
  ShellFileRead result;
  const std::string name = relative.AsUTF8Unsafe();
  base::ScopedFD fd = OpenForReading(folder.Append(relative));
  if (!fd.is_valid()) {
    // A file the folder doesn't have comes from the binary (generated Mojo
    // bindings, strings). One it has but can't read is an error.
    const int error = errno;
    if (error != ENOENT && error != ENOTDIR) {
      result.refusal = name + " cannot be read" + Because(error);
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

ShellSourceLoad::ShellSourceLoad(base::FilePath folder)
    : folder_(std::move(folder)) {}

ShellSourceLoad::~ShellSourceLoad() = default;

ShellFileRead ShellSourceLoad::Read(const base::FilePath& relative) {
  ShellFileRead result;
  if (refusal() || relative.empty() || relative.IsAbsolute() ||
      relative.ReferencesParent()) {
    return result;
  }
  std::optional<std::string> why = CheckShellFolder(folder_);
  if (!why) {
    result = ReadShellFile(folder_, relative);
    if (result.bytes) {
      base::AutoLock lock(lock_);
      if (refusal_) {
        // Another worker refused this load while we were reading.
        result.bytes.reset();
        return result;
      }
      served_from_folder_ = true;
      return result;
    }
    why = std::move(result.refusal);
    result.refusal.reset();
  }
  if (why && Refuse(*why)) {
    result.refusal = std::move(why);
  }
  return result;
}

bool ShellSourceLoad::Refuse(std::string reason) {
  base::AutoLock lock(lock_);
  if (refusal_) {
    return false;
  }
  refusal_ = std::move(reason);
  refused_mid_load_ = served_from_folder_;
  return true;
}

std::optional<std::string> ShellSourceLoad::refusal() const {
  base::AutoLock lock(lock_);
  return refusal_;
}

bool ShellSourceLoad::refused_mid_load() const {
  base::AutoLock lock(lock_);
  return refused_mid_load_;
}

}  // namespace koan
