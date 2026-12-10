// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_shell_source_check.h"

#include <sys/stat.h>
#include <unistd.h>

#include <optional>
#include <string>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/memory/scoped_refptr.h"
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

// The ownership rule, as a table: owner, group, mode, the process's euid, and
// the start of the refusal (empty: accepted).
TEST(KoanShellSourceCheck, OwnershipTable) {
  struct Row {
    uid_t uid;
    gid_t gid;
    mode_t mode;
    uid_t euid;
    const char* refusal;
  } rows[] = {
      // The user's own, not writable by others.
      {1000, 1000, S_IFDIR | 0755, 1000, ""},
      {1000, 20, S_IFDIR | 0700, 1000, ""},
      {1000, 1000, S_IFREG | 0644, 1000, ""},
      // Root's, read-only for everyone else (an installed build).
      {0, 0, S_IFDIR | 0755, 1000, ""},
      {0, 0, S_IFREG | 0444, 1000, ""},
      // `unshare -r`: the real user is uid 0 inside, and so is their folder.
      {0, 0, S_IFDIR | 0755, 0, ""},
      // Someone else's: another user, or the overflow uid (a folder whose
      // owner a user namespace doesn't map, such as the real root's).
      {1001, 1001, S_IFDIR | 0755, 1000,
       "is owned by uid 1001, not by you (uid 1000) or root"},
      {65534, 65534, S_IFDIR | 0755, 0,
       "is owned by uid 65534, not by you (uid 0) or root"},
      // The Mac user's files on a container's bind mount (uid 501).
      {501, 20, S_IFDIR | 0755, 1000,
       "is owned by uid 501, not by you (uid 1000) or root"},
      // Writable by other users, the user's or root's.
      {1000, 1000, S_IFDIR | 0757, 1000,
       "is writable by other users (mode 0757; run chmod go-w on it)"},
      {1000, 1000, S_IFDIR | 01777, 1000,
       "is writable by other users (mode 1777; run chmod go-w on it)"},
      {0, 0, S_IFDIR | 0777, 1000, "is writable by other users"},
      // Writable by its group: refused whatever the group, the user's
      // private one (umask 002 on Fedora) included.
      {1000, 1000, S_IFDIR | 0775, 1000,
       "is writable by its group (mode 0775; run chmod g-w on it)"},
      {1000, 100, S_IFREG | 0664, 1000,
       "is writable by its group (mode 0664; run chmod g-w on it)"},
      {0, 0, S_IFDIR | 0775, 1000, "is writable by its group"},
  };
  for (const Row& row : rows) {
    SCOPED_TRACE(testing::Message()
                 << "uid " << row.uid << " gid " << row.gid << " mode "
                 << std::oct << row.mode << " euid " << std::dec << row.euid);
    const std::optional<std::string> got =
        CheckOwnership(Stat(row.uid, row.gid, row.mode), row.euid);
    if (*row.refusal == '\0') {
      EXPECT_EQ(got, std::nullopt);
    } else {
      ASSERT_TRUE(got);
      EXPECT_TRUE(got->starts_with(row.refusal)) << *got;
    }
  }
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
    if (RootRefusal()) {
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
  EXPECT_TRUE(CheckShellFolder(dir_.GetPath().Append("nope"))
                  .value_or("")
                  .starts_with("the folder does not exist"));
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
  EXPECT_EQ(CheckShellFolder(folder_),
            "the folder is writable by other users (mode 0757; run chmod go-w "
            "on it)");
}

TEST_F(KoanShellSourceFolder, AGroupWritableFolderIsRefused) {
  ASSERT_TRUE(base::SetPosixFilePermissions(folder_, 0775));
  EXPECT_EQ(CheckShellFolder(folder_),
            "the folder is writable by its group (mode 0775; run chmod g-w on "
            "it)");
}

TEST_F(KoanShellSourceFolder, AnUnreadableFolderIsAnError) {
  if (geteuid() == 0) {
    GTEST_SKIP() << "root of a user namespace reads any mode";
  }
  ASSERT_TRUE(base::SetPosixFilePermissions(folder_, 0300));
  const std::optional<std::string> why = CheckShellFolder(folder_);
  // Restored first, so the temporary folder can be removed whatever happens.
  ASSERT_TRUE(base::SetPosixFilePermissions(folder_, 0755));
  ASSERT_TRUE(why);
  EXPECT_TRUE(why->starts_with("the folder cannot be read (")) << *why;
}

TEST_F(KoanShellSourceFolder, AWorldWritableFileIsRefused) {
  Write("app.js", "export {};");
  ASSERT_TRUE(base::SetPosixFilePermissions(folder_.Append("app.js"), 0646));
  ShellFileRead read = ReadShellFile(folder_, base::FilePath("app.js"));
  EXPECT_FALSE(read.bytes);
  EXPECT_EQ(read.refusal,
            "app.js is writable by other users (mode 0646; run chmod go-w on "
            "it)");
}

TEST_F(KoanShellSourceFolder, AnUnreadableFileIsAnError) {
  if (geteuid() == 0) {
    GTEST_SKIP() << "root of a user namespace reads any mode";
  }
  Write("app.js", "export {};");
  ASSERT_TRUE(base::SetPosixFilePermissions(folder_.Append("app.js"), 0200));
  ShellFileRead read = ReadShellFile(folder_, base::FilePath("app.js"));
  EXPECT_FALSE(read.bytes);
  ASSERT_TRUE(read.refusal);
  EXPECT_TRUE(read.refusal->starts_with("app.js cannot be read ("))
      << *read.refusal;
}

TEST_F(KoanShellSourceFolder, AMissingFileComesFromTheBinary) {
  ShellFileRead read =
      ReadShellFile(folder_, base::FilePath("tab_strip/tab.mojom-webui.js"));
  EXPECT_FALSE(read.bytes);
  EXPECT_FALSE(read.refusal);
}

// A refusal holds for the rest of its load: nothing more of that load comes
// from the folder, even once the folder is fine again.
TEST_F(KoanShellSourceFolder, ARefusalHoldsForItsLoad) {
  Write("app.js", "export {};");
  auto load = base::MakeRefCounted<ShellSourceLoad>(folder_);
  EXPECT_TRUE(load->Read(base::FilePath("app.js")).bytes);
  EXPECT_FALSE(load->refusal());

  ASSERT_TRUE(base::SetPosixFilePermissions(folder_, 0757));
  ShellFileRead refused = load->Read(base::FilePath("app.js"));
  EXPECT_FALSE(refused.bytes);
  ASSERT_TRUE(refused.refusal);
  EXPECT_TRUE(refused.refusal->starts_with("the folder is writable"));
  EXPECT_EQ(load->refusal(), refused.refusal);
  EXPECT_TRUE(load->refused_mid_load());

  // Fixed: this load still serves nothing from the folder, and reports the
  // refusal only once.
  ASSERT_TRUE(base::SetPosixFilePermissions(folder_, 0755));
  ShellFileRead after = load->Read(base::FilePath("app.js"));
  EXPECT_FALSE(after.bytes);
  EXPECT_FALSE(after.refusal);
  EXPECT_TRUE(load->refusal());
  EXPECT_TRUE(load->refused_mid_load());
}

// Not sticky across loads: a folder that a build removed and wrote again is
// served by the next load (a shell reload).
TEST_F(KoanShellSourceFolder, TheNextLoadChecksAfresh) {
  Write("app.js", "export {};");
  ASSERT_TRUE(base::DeletePathRecursively(folder_));
  auto first = base::MakeRefCounted<ShellSourceLoad>(folder_);
  ShellFileRead missing = first->Read(base::FilePath("app.js"));
  EXPECT_FALSE(missing.bytes);
  ASSERT_TRUE(missing.refusal);
  EXPECT_TRUE(missing.refusal->starts_with("the folder does not exist"));
  EXPECT_FALSE(first->refused_mid_load());

  ASSERT_TRUE(base::CreateDirectory(folder_));
  ASSERT_TRUE(base::SetPosixFilePermissions(folder_, 0755));
  Write(kShellEntryModule, "export {};");
  Write("app.js", "export {};");
  auto second = base::MakeRefCounted<ShellSourceLoad>(folder_);
  EXPECT_TRUE(second->Read(base::FilePath("app.js")).bytes);
  EXPECT_FALSE(second->refusal());
  EXPECT_TRUE(first->refusal());
}

// A file the folder doesn't have, or a path out of the folder, comes from the
// binary without refusing the load.
TEST_F(KoanShellSourceFolder, MissingFilesAndEscapesDontRefuse) {
  auto load = base::MakeRefCounted<ShellSourceLoad>(folder_);
  EXPECT_FALSE(
      load->Read(base::FilePath("tab_strip/tab.mojom-webui.js")).bytes);
  EXPECT_FALSE(load->Read(base::FilePath("../out/webui_browser.js")).bytes);
  EXPECT_FALSE(load->Read(base::FilePath("/etc/passwd")).bytes);
  EXPECT_FALSE(load->refusal());
}

}  // namespace
}  // namespace koan
