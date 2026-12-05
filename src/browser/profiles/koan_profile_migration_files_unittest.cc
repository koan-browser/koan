// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/profiles/koan_profile_migration_files.h"

#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::real_profiles::migration {
namespace {

using Kind = SharedFile::Kind;

constexpr char kExtension[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";

class KoanProfileMigrationFilesTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(user_data_.CreateUniqueTempDir());
    host_ = user_data_.GetPath().AppendASCII("Default");
    profile_ = user_data_.GetPath().AppendASCII("Profile 1");
    partition_ = PartitionDir(host_, "koanuserswork");
  }

  static void Write(const base::FilePath& file, std::string_view text) {
    ASSERT_TRUE(base::CreateDirectory(file.DirName()));
    ASSERT_TRUE(base::WriteFile(file, text));
  }

  static std::string Read(const base::FilePath& file) {
    std::string text;
    return base::ReadFileToString(file, &text) ? text : "(missing)";
  }

  // A container's partition with a cookie jar and a page's storage.
  void WritePartition() {
    Write(partition_.AppendASCII("Network").AppendASCII("Cookies"), "jar");
    Write(partition_.AppendASCII("Local Storage")
              .AppendASCII("leveldb")
              .AppendASCII("000003.log"),
          "kept");
  }

  // A SQLite database at `path` with `tables`, each with one row.
  static void WriteDatabase(const base::FilePath& path,
                            const std::vector<std::string>& tables) {
    ASSERT_TRUE(base::CreateDirectory(path.DirName()));
    sql::Database db(sql::Database::Tag("Test"));
    ASSERT_TRUE(db.Open(path));
    for (const std::string& table : tables) {
      ASSERT_TRUE(db.Execute("CREATE TABLE " + table + " (value TEXT)"));
      ASSERT_TRUE(db.Execute("INSERT INTO " + table + " (value) VALUES ('" +
                             table + "')"));
    }
  }

  static int RowsIn(const base::FilePath& path, const std::string& table) {
    sql::Database db(sql::Database::Tag("Test"));
    if (!db.Open(path) || !db.DoesTableExist(table)) {
      return -1;
    }
    sql::Statement count(
        db.GetUniqueStatement("SELECT COUNT(*) FROM " + table));
    return count.Step() ? count.ColumnInt(0) : -1;
  }

  static std::vector<SharedFile> Files() {
    return {{FILE_PATH_LITERAL("Login Data"), Kind::kDatabase},
            {FILE_PATH_LITERAL("Web Data"), Kind::kWebData},
            {FILE_PATH_LITERAL("Bookmarks"), Kind::kFile}};
  }

  base::ScopedTempDir user_data_;
  base::FilePath host_;
  base::FilePath profile_;
  base::FilePath partition_;
};

TEST_F(KoanProfileMigrationFilesTest, JournalIsWrittenAndRead) {
  EXPECT_FALSE(ReadJournal(user_data_.GetPath()));
  Journal journal;
  Entry entry;
  entry.container.container = "user:swork";
  entry.container.domain = "koanuserswork";
  entry.container.name = "Work";
  entry.dir = "Profile 1";
  journal.entries = {entry};
  ASSERT_TRUE(WriteJournal(user_data_.GetPath(), journal));
  EXPECT_EQ(journal, ReadJournal(user_data_.GetPath()));
  DeleteJournal(user_data_.GetPath());
  EXPECT_FALSE(base::PathExists(JournalPath(user_data_.GetPath())));
}

// The partition's folder becomes the profile's: the same layout, every file.
TEST_F(KoanProfileMigrationFilesTest, ThePartitionBecomesTheProfileFolder) {
  WritePartition();
  ASSERT_TRUE(MovePartition(partition_, profile_));
  EXPECT_EQ("jar",
            Read(profile_.AppendASCII("Network").AppendASCII("Cookies")));
  EXPECT_EQ("kept", Read(profile_.AppendASCII("Local Storage")
                             .AppendASCII("leveldb")
                             .AppendASCII("000003.log")));
  EXPECT_FALSE(base::PathExists(partition_));
  // "Storage/ext/<domain>" goes with it.
  EXPECT_FALSE(base::PathExists(partition_.DirName()));
}

TEST_F(KoanProfileMigrationFilesTest, AContainerWithNoDataGetsAnEmptyFolder) {
  ASSERT_TRUE(MovePartition(partition_, profile_));
  EXPECT_TRUE(base::DirectoryExists(profile_));
  EXPECT_TRUE(base::IsDirectoryEmpty(profile_));
}

// Run again after a crash, the move is done once the profile folder is
// there: a partition folder made since is never moved over it nor deleted.
TEST_F(KoanProfileMigrationFilesTest, RunAgainTheMoveIsDone) {
  WritePartition();
  ASSERT_TRUE(MovePartition(partition_, profile_));
  Write(partition_.AppendASCII("Network").AppendASCII("Cookies"), "new");
  // A half copy across volumes, left by a crash.
  Write(user_data_.GetPath()
            .AppendASCII("Profile 1.koan-moving")
            .AppendASCII("half"),
        "x");
  ASSERT_TRUE(MovePartition(partition_, profile_));
  EXPECT_EQ("jar",
            Read(profile_.AppendASCII("Network").AppendASCII("Cookies")));
  EXPECT_EQ("new",
            Read(partition_.AppendASCII("Network").AppendASCII("Cookies")));
  EXPECT_FALSE(base::PathExists(
      user_data_.GetPath().AppendASCII("Profile 1.koan-moving")));
}

TEST_F(KoanProfileMigrationFilesTest, MovesBackForARollback) {
  WritePartition();
  ASSERT_TRUE(MovePartition(partition_, profile_));
  ASSERT_TRUE(MovePartitionBack(profile_, partition_));
  EXPECT_EQ("jar",
            Read(partition_.AppendASCII("Network").AppendASCII("Cookies")));
  EXPECT_FALSE(base::PathExists(profile_));
  // Not moved: nothing to do.
  EXPECT_TRUE(MovePartitionBack(profile_, partition_));
  // An empty profile folder (a container with no data) just goes.
  ASSERT_TRUE(base::CreateDirectory(profile_));
  base::DeletePathRecursively(partition_);
  EXPECT_TRUE(MovePartitionBack(profile_, partition_));
  EXPECT_FALSE(base::PathExists(profile_));
  EXPECT_FALSE(base::PathExists(partition_));
}

TEST_F(KoanProfileMigrationFilesTest, NeverMovesBackOverAPartition) {
  WritePartition();
  Write(profile_.AppendASCII("Network").AppendASCII("Cookies"), "moved");
  EXPECT_FALSE(MovePartitionBack(profile_, partition_));
  EXPECT_EQ("jar",
            Read(partition_.AppendASCII("Network").AppendASCII("Cookies")));
  EXPECT_EQ("moved",
            Read(profile_.AppendASCII("Network").AppendASCII("Cookies")));
}

TEST_F(KoanProfileMigrationFilesTest, MovesTheCacheOrDropsIt) {
  const base::FilePath cache = user_data_.GetPath().AppendASCII("cache");
  const base::FilePath partition_cache =
      PartitionDir(cache.AppendASCII("Default"), "koanuserswork");
  const base::FilePath profile_cache = cache.AppendASCII("Profile 1");
  Write(partition_cache.AppendASCII("Cache").AppendASCII("index"), "c");
  MoveCache(partition_cache, profile_cache);
  EXPECT_EQ("c", Read(profile_cache.AppendASCII("Cache").AppendASCII("index")));
  EXPECT_FALSE(base::PathExists(partition_cache));
  // The profile has a cache already: the partition's is only dropped.
  Write(partition_cache.AppendASCII("Cache").AppendASCII("index"), "old");
  MoveCache(partition_cache, profile_cache);
  EXPECT_EQ("c", Read(profile_cache.AppendASCII("Cache").AppendASCII("index")));
  EXPECT_FALSE(base::PathExists(partition_cache));
}

// Passwords, autofill and bookmarks are copied, Web Data without its
// sign-in tokens; the host keeps its own.
TEST_F(KoanProfileMigrationFilesTest, CopiesTheSharedFiles) {
  WriteDatabase(host_.AppendASCII("Login Data"), {"logins"});
  WriteDatabase(host_.AppendASCII("Web Data"),
                {"autofill", "keywords", "token_service"});
  Write(host_.AppendASCII("Bookmarks"), R"({"roots": {}})");
  ASSERT_TRUE(base::CreateDirectory(profile_));
  ASSERT_TRUE(CopySharedData(host_, profile_, Files()));
  EXPECT_EQ(1, RowsIn(profile_.AppendASCII("Login Data"), "logins"));
  EXPECT_EQ(1, RowsIn(profile_.AppendASCII("Web Data"), "autofill"));
  EXPECT_EQ(1, RowsIn(profile_.AppendASCII("Web Data"), "keywords"));
  EXPECT_EQ(0, RowsIn(profile_.AppendASCII("Web Data"), "token_service"));
  EXPECT_EQ(R"({"roots": {}})", Read(profile_.AppendASCII("Bookmarks")));
  // The host's are as they were.
  EXPECT_EQ(1, RowsIn(host_.AppendASCII("Web Data"), "token_service"));
  EXPECT_EQ(1, RowsIn(host_.AppendASCII("Login Data"), "logins"));
  // No temporary copy left.
  EXPECT_FALSE(base::PathExists(profile_.AppendASCII("Web Data.koan-copy")));
}

TEST_F(KoanProfileMigrationFilesTest, NeverCopiesOverTheProfilesOwn) {
  Write(host_.AppendASCII("Bookmarks"), "host");
  Write(profile_.AppendASCII("Bookmarks"), "own");
  ASSERT_TRUE(CopySharedData(host_, profile_, Files()));
  EXPECT_EQ("own", Read(profile_.AppendASCII("Bookmarks")));
  // What the host doesn't have isn't made.
  EXPECT_FALSE(base::PathExists(profile_.AppendASCII("Login Data")));
}

TEST_F(KoanProfileMigrationFilesTest, NoProfileFolderNoCopy) {
  Write(host_.AppendASCII("Bookmarks"), "host");
  EXPECT_FALSE(CopySharedData(host_, profile_, Files()));
}

// A rollback leaves the folder as the partition was.
TEST_F(KoanProfileMigrationFilesTest, RemovesWhatWasCopied) {
  WritePartition();
  ASSERT_TRUE(MovePartition(partition_, profile_));
  Write(host_.AppendASCII("Bookmarks"), "host");
  WriteDatabase(host_.AppendASCII("Login Data"), {"logins"});
  ASSERT_TRUE(CopySharedData(host_, profile_, Files()));
  Write(profile_.AppendASCII("Local Extension Settings")
            .AppendASCII(kExtension)
            .AppendASCII("CURRENT"),
        "x");
  Write(profile_.AppendASCII("IndexedDB")
            .AppendASCII(std::string("chrome-extension_") + kExtension +
                         "_0.indexeddb.leveldb")
            .AppendASCII("CURRENT"),
        "x");
  Write(profile_.AppendASCII("IndexedDB")
            .AppendASCII("https_site.test_0.indexeddb.leveldb")
            .AppendASCII("CURRENT"),
        "site");
  RemoveCopiedData(profile_, Files(), {kExtension});
  EXPECT_FALSE(base::PathExists(profile_.AppendASCII("Bookmarks")));
  EXPECT_FALSE(base::PathExists(profile_.AppendASCII("Login Data")));
  EXPECT_FALSE(
      base::PathExists(profile_.AppendASCII("Local Extension Settings")));
  EXPECT_FALSE(
      base::PathExists(profile_.AppendASCII("IndexedDB")
                           .AppendASCII(std::string("chrome-extension_") +
                                        kExtension + "_0.indexeddb.leveldb")));
  // The partition's own data stays.
  EXPECT_EQ("site", Read(profile_.AppendASCII("IndexedDB")
                             .AppendASCII("https_site.test_0.indexeddb.leveldb")
                             .AppendASCII("CURRENT")));
  EXPECT_EQ("jar",
            Read(profile_.AppendASCII("Network").AppendASCII("Cookies")));
  ASSERT_TRUE(MovePartitionBack(profile_, partition_));
  EXPECT_EQ("jar",
            Read(partition_.AppendASCII("Network").AppendASCII("Cookies")));
}

}  // namespace
}  // namespace koan::real_profiles::migration
