// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_SOURCE_IN_USE_H_
#define KOAN_BROWSER_IMPORTER_KOAN_SOURCE_IN_USE_H_

#include "base/files/file_path.h"

namespace koan::importer {

// Whether a Chromium-based browser has its "User Data" folder
// `user_data_dir` open (#648: the one-click import waits until it has quit).
// Blocking file IO. Only reads, and never signals the browser:
// - its SingletonLock (Chromium's ProcessSingleton link, removed when the
//   browser quits) is there, and
// - one of its profiles' History database (open for as long as the profile
//   is loaded) has a lock on it, which fcntl(F_GETLK) tests without taking
//   one. SQLite's locks are the kernel's, so this holds across PID
//   namespaces (Koan's Flatpak, another browser's sandbox), where the PID in
//   SingletonLock means nothing. A SingletonLock that a crash left behind
//   has no locked History, and counts as quit.
bool IsChromiumUserDataInUse(const base::FilePath& user_data_dir);

// Whether another process has a POSIX lock on any part of the regular file
// `path`. Never follows a link, never blocks on a FIFO.
bool IsFileLockedByAnotherProcess(const base::FilePath& path);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_SOURCE_IN_USE_H_
