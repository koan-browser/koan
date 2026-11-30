// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_site_storage_staging.h"

#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/time/time.h"
#include "koan/browser/importer/koan_chromium_site_data.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::importer {

namespace {

// 2026-11-30 15:30:45 UTC.
base::Time Now() {
  base::Time time;
  EXPECT_TRUE(base::Time::FromUTCString("30 Nov 2026 15:30:45", &time));
  return time;
}

constexpr char kStamp[] = "20261130-153045";

void Touch(const base::FilePath& file, std::string_view contents = "x") {
  ASSERT_TRUE(base::CreateDirectory(file.DirName()));
  ASSERT_TRUE(base::WriteFile(file, contents));
}

std::string Read(const base::FilePath& file) {
  std::string contents;
  return base::ReadFileToString(file, &contents) ? contents : "missing";
}

class KoanSiteStorageStagingTest : public testing::Test {
 protected:
  void SetUp() override { ASSERT_TRUE(dir_.CreateUniqueTempDir()); }

  const base::FilePath& profile() const { return dir_.GetPath(); }
  base::FilePath slot() const { return StagingSlotDir(profile(), "0"); }
  base::FilePath staging() const {
    return profile().AppendASCII(kSiteStorageStagingDir);
  }

  base::ScopedTempDir dir_;
};

}  // namespace

TEST_F(KoanSiteStorageStagingTest, NothingStaged) {
  EXPECT_EQ(ApplyStagingResult::kNothingStaged,
            ApplyStagedSiteStorage(profile(), Now()));
  EXPECT_FALSE(HasStagingManifest(profile()));
}

// A staging whose import didn't finish (no manifest) is removed, untouched.
TEST_F(KoanSiteStorageStagingTest, UnfinishedStagingIsRemoved) {
  Touch(slot().AppendASCII("Local Storage").AppendASCII("new"));
  Touch(profile().AppendASCII("Local Storage").AppendASCII("old"));
  EXPECT_EQ(ApplyStagingResult::kNothingStaged,
            ApplyStagedSiteStorage(profile(), Now()));
  EXPECT_FALSE(base::PathExists(staging()));
  EXPECT_EQ("x",
            Read(profile().AppendASCII("Local Storage").AppendASCII("old")));
}

// The staged folders replace the profile's; its own are kept beside them
// until the start after a good one.
TEST_F(KoanSiteStorageStagingTest, SwapsAndKeepsTheReplaced) {
  Touch(slot().AppendASCII("Local Storage").AppendASCII("leveldb"), "new");
  Touch(slot().AppendASCII("IndexedDB").AppendASCII("db"), "idb");
  Touch(profile().AppendASCII("Local Storage").AppendASCII("leveldb"), "old");
  Touch(profile().AppendASCII("Preferences"), "prefs");
  ASSERT_TRUE(WriteStagingManifest(
      profile(), {{.slot = "0", .folders = {"Local Storage", "IndexedDB"}}}));
  ASSERT_TRUE(HasStagingManifest(profile()));

  EXPECT_EQ(ApplyStagingResult::kApplied,
            ApplyStagedSiteStorage(profile(), Now()));
  EXPECT_EQ(
      "new",
      Read(profile().AppendASCII("Local Storage").AppendASCII("leveldb")));
  EXPECT_EQ("idb", Read(profile().AppendASCII("IndexedDB").AppendASCII("db")));
  const base::FilePath replaced =
      profile().AppendASCII(std::string("Local Storage.replaced-") + kStamp);
  EXPECT_EQ("old", Read(replaced.AppendASCII("leveldb")));
  // Nothing else is touched; the staging is gone.
  EXPECT_EQ("prefs", Read(profile().AppendASCII("Preferences")));
  EXPECT_FALSE(base::PathExists(staging()));

  // Kept while no start after the swap has been good.
  EXPECT_TRUE(TakeReplacedAfterGoodStart(profile()).empty());
  EXPECT_TRUE(base::PathExists(replaced));
  MarkGoodStart(profile());
  EXPECT_EQ(std::vector<base::FilePath>{replaced},
            TakeReplacedAfterGoodStart(profile()));
  // Taken once.
  EXPECT_TRUE(TakeReplacedAfterGoodStart(profile()).empty());
}

// A container's partition, inside the profile's folder, made if missing.
TEST_F(KoanSiteStorageStagingTest, SwapsIntoAContainersPartition) {
  const base::FilePath partition =
      base::FilePath::FromASCII("Storage/ext/koanusersabc/def");
  Touch(slot().AppendASCII("Local Storage").AppendASCII("leveldb"), "new");
  ASSERT_TRUE(WriteStagingManifest(
      profile(),
      {{.partition = partition, .slot = "0", .folders = {"Local Storage"}}}));
  EXPECT_EQ(ApplyStagingResult::kApplied,
            ApplyStagedSiteStorage(profile(), Now()));
  EXPECT_EQ("new", Read(profile()
                            .Append(partition)
                            .AppendASCII("Local Storage")
                            .AppendASCII("leveldb")));
}

// A move that fails (here: a folder the manifest names isn't staged) puts
// back the ones made: the profile's storage is as it was.
TEST_F(KoanSiteStorageStagingTest, RollsBackAFailedSwap) {
  Touch(slot().AppendASCII("Local Storage").AppendASCII("leveldb"), "new");
  Touch(profile().AppendASCII("Local Storage").AppendASCII("leveldb"), "old");
  Touch(profile().AppendASCII("IndexedDB").AppendASCII("db"), "own idb");
  ASSERT_TRUE(WriteStagingManifest(
      profile(), {{.slot = "0", .folders = {"Local Storage", "IndexedDB"}}}));

  EXPECT_EQ(ApplyStagingResult::kFailed,
            ApplyStagedSiteStorage(profile(), Now()));
  EXPECT_EQ(
      "old",
      Read(profile().AppendASCII("Local Storage").AppendASCII("leveldb")));
  EXPECT_EQ("own idb",
            Read(profile().AppendASCII("IndexedDB").AppendASCII("db")));
  EXPECT_FALSE(base::PathExists(
      profile().AppendASCII(std::string("Local Storage.replaced-") + kStamp)));
  // Not tried again at every start.
  EXPECT_FALSE(base::PathExists(staging()));
  MarkGoodStart(profile());
  EXPECT_TRUE(TakeReplacedAfterGoodStart(profile()).empty());
}

// A manifest naming anything but storage folders, or a partition outside the
// profile's folder, moves nothing.
TEST_F(KoanSiteStorageStagingTest, RefusesAnInvalidManifest) {
  Touch(slot().AppendASCII("Preferences").AppendASCII("x"));
  Touch(profile().AppendASCII("Preferences").AppendASCII("x"), "own");
  for (const StagedPartition& bad : std::vector<StagedPartition>{
           {.slot = "0", .folders = {"Preferences"}},
           {.slot = "0", .folders = {"../Local Storage"}},
           {.partition = base::FilePath::FromASCII("../other"),
            .slot = "0",
            .folders = {"Local Storage"}},
           {.slot = "../0", .folders = {"Local Storage"}}}) {
    Touch(slot().AppendASCII("Preferences").AppendASCII("x"));
    ASSERT_TRUE(WriteStagingManifest(profile(), {bad}));
    EXPECT_EQ(ApplyStagingResult::kFailed,
              ApplyStagedSiteStorage(profile(), Now()));
    EXPECT_EQ("own",
              Read(profile().AppendASCII("Preferences").AppendASCII("x")));
    EXPECT_FALSE(base::PathExists(staging()));
  }
}

// Every folder the import copies (koan_chromium_site_data.h) can be swapped.
TEST_F(KoanSiteStorageStagingTest, TakesEveryStorageFolder) {
  const std::vector<std::string> folders = StorageFoldersToCopy(0, 0);
  for (const std::string& folder : folders) {
    Touch(slot().AppendASCII(folder).AppendASCII("f"), folder);
  }
  ASSERT_TRUE(
      WriteStagingManifest(profile(), {{.slot = "0", .folders = folders}}));
  EXPECT_EQ(ApplyStagingResult::kApplied,
            ApplyStagedSiteStorage(profile(), Now()));
  for (const std::string& folder : folders) {
    EXPECT_EQ(folder, Read(profile().AppendASCII(folder).AppendASCII("f")));
  }
}

}  // namespace koan::importer
