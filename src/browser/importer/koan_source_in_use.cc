// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_source_in_use.h"

#include <fcntl.h>
#include <sys/stat.h>

#include "base/files/file_util.h"
#include "base/files/scoped_file.h"
#include "base/posix/eintr_wrapper.h"
#include "koan/browser/importer/koan_import_sources.h"

namespace koan::importer {

bool IsFileLockedByAnotherProcess(const base::FilePath& path) {
  // Read-only: testing for a lock needs no write access, and the other
  // browser's folder is never written to.
  base::ScopedFD fd(HANDLE_EINTR(
      open(path.value().c_str(),
           O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY)));
  if (!fd.is_valid()) {
    return false;
  }
  struct stat info = {};
  if (fstat(fd.get(), &info) != 0 || !S_ISREG(info.st_mode)) {
    return false;
  }
  // The whole file, as a write lock would need it: any lock another process
  // holds on it (SQLite's are on a few bytes past 1 GiB) conflicts. A lock
  // of this process's own is never reported (POSIX).
  struct flock lock = {};
  lock.l_type = F_WRLCK;
  lock.l_whence = SEEK_SET;
  lock.l_start = 0;
  lock.l_len = 0;
  if (HANDLE_EINTR(fcntl(fd.get(), F_GETLK, &lock)) != 0) {
    return false;
  }
  return lock.l_type != F_UNLCK;
}

bool IsChromiumUserDataInUse(const base::FilePath& user_data_dir) {
  if (!base::IsLink(user_data_dir.Append("SingletonLock"))) {
    return false;
  }
  for (const ProfileDir& profile : ChromiumProfilesWithData(user_data_dir)) {
    if (IsFileLockedByAnotherProcess(profile.path.Append("History"))) {
      return true;
    }
  }
  return false;
}

}  // namespace koan::importer
