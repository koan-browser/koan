// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_source_in_use.h"

#include <fcntl.h>
#include <sys/stat.h>

#include <string_view>

#include "base/files/file.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "build/build_config.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::importer {

namespace {

void Write(const base::FilePath& file, std::string_view contents) {
  ASSERT_TRUE(base::CreateDirectory(file.DirName()));
  ASSERT_TRUE(base::WriteFile(file, contents));
}

// A browser's "User Data" folder with one profile (its History, which makes
// it a profile with data), and its SingletonLock when `locked`.
base::FilePath UserData(const base::ScopedTempDir& temp, bool singleton_lock) {
  const base::FilePath user_data = temp.GetPath().AppendASCII("User Data");
  Write(user_data.AppendASCII("Default/History"), "SQLite format 3");
  if (singleton_lock) {
    // As Chromium's ProcessSingleton writes it: "<host>-<pid>".
    EXPECT_TRUE(base::CreateSymbolicLink(
        base::FilePath("host-4242"), user_data.AppendASCII("SingletonLock")));
  }
  return user_data;
}

}  // namespace

// Quit: no SingletonLock.
TEST(KoanSourceInUseTest, NoSingletonLock) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  EXPECT_FALSE(IsChromiumUserDataInUse(UserData(temp, false)));
}

// A crash leaves the SingletonLock, but nothing holds the profile's History
// open: that browser has quit too, and the import doesn't wait forever.
TEST(KoanSourceInUseTest, StaleSingletonLock) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  EXPECT_FALSE(IsChromiumUserDataInUse(UserData(temp, true)));
}

#if BUILDFLAG(IS_LINUX)
// Open: the SingletonLock, and SQLite's lock on History (a few bytes past
// 1 GiB), here an open file description's lock, which this process's own
// F_GETLK sees as another process's would. Gone with the lock.
TEST(KoanSourceInUseTest, OpenWhileHistoryLocked) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath user_data = UserData(temp, true);
  base::File history(
      user_data.AppendASCII("Default/History"),
      base::File::FLAG_OPEN | base::File::FLAG_READ | base::File::FLAG_WRITE);
  ASSERT_TRUE(history.IsValid());
  struct flock lock = {};
  lock.l_type = F_WRLCK;
  lock.l_whence = SEEK_SET;
  lock.l_start = 1 << 30;
  lock.l_len = 1;
  ASSERT_EQ(0, fcntl(history.GetPlatformFile(), F_OFD_SETLK, &lock));
  EXPECT_TRUE(IsChromiumUserDataInUse(user_data));
  history.Close();
  EXPECT_FALSE(IsChromiumUserDataInUse(user_data));
}
#endif  // BUILDFLAG(IS_LINUX)

// Another browser's folder may hold anything: a FIFO is never opened for
// reading (that would block), a link never followed.
TEST(KoanSourceInUseTest, NeverOpensSpecialFiles) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath fifo = temp.GetPath().AppendASCII("fifo");
  ASSERT_EQ(0, mkfifo(fifo.value().c_str(), 0600));
  EXPECT_FALSE(IsFileLockedByAnotherProcess(fifo));
  const base::FilePath file = temp.GetPath().AppendASCII("file");
  Write(file, "x");
  const base::FilePath link = temp.GetPath().AppendASCII("link");
  ASSERT_TRUE(base::CreateSymbolicLink(file, link));
  EXPECT_FALSE(IsFileLockedByAnotherProcess(link));
  EXPECT_FALSE(IsFileLockedByAnotherProcess(file));
  EXPECT_FALSE(
      IsFileLockedByAnotherProcess(temp.GetPath().AppendASCII("missing")));
}

}  // namespace koan::importer
