// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_shell_source_check.h"

#include <sys/stat.h>
#include <unistd.h>

#include <optional>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan {
namespace {

struct stat Stat(uid_t uid, gid_t gid, mode_t mode) {
  struct stat st = {};
  st.st_uid = uid;
  st.st_gid = gid;
  st.st_mode = mode;
  return st;
}

TEST(KoanShellSourceCheck, OwnFolderNotWritableByOthersPasses) {
  EXPECT_FALSE(CheckOwnership(Stat(1000, 1000, S_IFDIR | 0755), 1000, 1000));
  EXPECT_FALSE(
      CheckOwnership(Stat(1000, 20, S_IFDIR | 0755), 1000, std::nullopt));
}

TEST(KoanShellSourceCheck, SomeoneElsesFolderIsRefused) {
  EXPECT_EQ(CheckOwnership(Stat(0, 0, S_IFDIR | 0755), 1000, 1000),
            "is not owned by you");
  // The overflow uid: a folder whose owner a user namespace doesn't map.
  EXPECT_EQ(CheckOwnership(Stat(65534, 65534, S_IFDIR | 0755), 0, 0),
            "is not owned by you");
}

TEST(KoanShellSourceCheck, WritableByOthersIsRefused) {
  EXPECT_EQ(CheckOwnership(Stat(1000, 1000, S_IFDIR | 0757), 1000, 1000),
            "is writable by other users");
  EXPECT_EQ(CheckOwnership(Stat(1000, 1000, S_IFDIR | 01777), 1000, 1000),
            "is writable by other users");
}

TEST(KoanShellSourceCheck, GroupWriteOnlyForThePrivateGroup) {
  // umask 002 with a user private group (Fedora, Ubuntu): accepted.
  EXPECT_FALSE(CheckOwnership(Stat(1000, 1000, S_IFDIR | 0775), 1000, 1000));
  // A shared group, or no private group: refused.
  EXPECT_EQ(CheckOwnership(Stat(1000, 100, S_IFDIR | 0775), 1000, 1000),
            "is writable by its group");
  EXPECT_EQ(
      CheckOwnership(Stat(1000, 1000, S_IFDIR | 0775), 1000, std::nullopt),
      "is writable by its group");
}

TEST(KoanShellSourceCheck, UserNamespaceRootOwningItsFolderPasses) {
  // `unshare -r`: the real user is uid 0 inside, and so is their folder.
  EXPECT_FALSE(CheckOwnership(Stat(0, 0, S_IFDIR | 0755), 0, 0));
}

TEST(KoanShellSourceCheck, InitialUserNamespace) {
  EXPECT_TRUE(IsInitialUserNamespace("         0          0 4294967295\n"));
  // `unshare -r` as uid 1000, and a Flatpak sandbox.
  EXPECT_FALSE(IsInitialUserNamespace("         0       1000          1\n"));
  EXPECT_FALSE(IsInitialUserNamespace("      1000       1000          1\n"));
  // A namespace that maps many ranges, one of them starting at 0.
  EXPECT_FALSE(IsInitialUserNamespace("0 0 1000\n1000 100000 65536\n"));
  EXPECT_FALSE(IsInitialUserNamespace(""));
}

class KoanShellSourceFolder : public testing::Test {
 protected:
  void SetUp() override {
    if (IsRealRoot()) {
      GTEST_SKIP() << "the folder checks refuse root";
    }
    ASSERT_TRUE(dir_.CreateUniqueTempDir());
    folder_ = dir_.GetPath().Append("out");
    ASSERT_TRUE(base::CreateDirectory(folder_));
    ASSERT_TRUE(base::SetPosixFilePermissions(folder_, 0755));
    Write(kShellEntryModule, "export {};");
  }

  void Write(const char* name, const char* text) {
    const base::FilePath path = folder_.Append(name);
    ASSERT_TRUE(base::WriteFile(path, text));
    ASSERT_TRUE(base::SetPosixFilePermissions(path, 0644));
  }

  base::ScopedTempDir dir_;
  base::FilePath folder_;
};

TEST_F(KoanShellSourceFolder, AShellBuildPasses) {
  EXPECT_EQ(CheckShellFolder(folder_), std::nullopt);
  ShellFileRead read =
      ReadShellFile(folder_, base::FilePath(kShellEntryModule));
  EXPECT_FALSE(read.refusal);
  ASSERT_TRUE(read.bytes);
  EXPECT_EQ(read.bytes->size(), 10u);
}

TEST_F(KoanShellSourceFolder, AMissingFolderIsAnError) {
  EXPECT_EQ(CheckShellFolder(dir_.GetPath().Append("nope")),
            "the folder does not exist");
}

TEST_F(KoanShellSourceFolder, AFileIsNotAFolder) {
  EXPECT_EQ(CheckShellFolder(folder_.Append(kShellEntryModule)),
            "it is not a folder");
}

TEST_F(KoanShellSourceFolder, AFolderWithoutTheEntryModuleIsAnError) {
  EXPECT_EQ(CheckShellFolder(dir_.GetPath()),
            "the folder has no webui_browser.js (is it the shell's out "
            "folder?)");
}

TEST_F(KoanShellSourceFolder, AWorldWritableFolderIsRefused) {
  ASSERT_TRUE(base::SetPosixFilePermissions(folder_, 0757));
  EXPECT_EQ(CheckShellFolder(folder_), "the folder is writable by other users");
}

TEST_F(KoanShellSourceFolder, AnUnreadableFolderIsAnError) {
  ASSERT_TRUE(base::SetPosixFilePermissions(folder_, 0300));
  EXPECT_EQ(CheckShellFolder(folder_), "the folder cannot be read");
  ASSERT_TRUE(base::SetPosixFilePermissions(folder_, 0755));
}

TEST_F(KoanShellSourceFolder, AWorldWritableFileIsRefused) {
  Write("app.js", "export {};");
  ASSERT_TRUE(base::SetPosixFilePermissions(folder_.Append("app.js"), 0646));
  ShellFileRead read = ReadShellFile(folder_, base::FilePath("app.js"));
  EXPECT_FALSE(read.bytes);
  EXPECT_EQ(read.refusal, "app.js is writable by other users");
}

TEST_F(KoanShellSourceFolder, AnUnreadableFileIsAnError) {
  Write("app.js", "export {};");
  ASSERT_TRUE(base::SetPosixFilePermissions(folder_.Append("app.js"), 0200));
  ShellFileRead read = ReadShellFile(folder_, base::FilePath("app.js"));
  EXPECT_FALSE(read.bytes);
  EXPECT_EQ(read.refusal, "app.js cannot be read");
}

TEST_F(KoanShellSourceFolder, AMissingFileComesFromTheBinary) {
  ShellFileRead read =
      ReadShellFile(folder_, base::FilePath("tab_strip/tab.mojom-webui.js"));
  EXPECT_FALSE(read.bytes);
  EXPECT_FALSE(read.refusal);
}

}  // namespace
}  // namespace koan
