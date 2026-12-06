// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_profile_replace.h"

#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/json/json_reader.h"
#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::importer {

namespace {

void Write(const base::FilePath& file, std::string_view contents) {
  ASSERT_TRUE(base::CreateDirectory(file.DirName()));
  ASSERT_TRUE(base::WriteFile(file, contents));
}

std::string Read(const base::FilePath& file) {
  std::string contents;
  base::ReadFileToString(file, &contents);
  return contents;
}

base::Time Noon() {
  base::Time time;
  EXPECT_TRUE(base::Time::FromUTCString("1 Dec 2026 12:00:00", &time));
  return time;
}

}  // namespace

// Koan's own settings stay; its data and everything of Chromium's go.
TEST(KoanProfileReplaceTest, KeptPreferences) {
  const base::DictValue prefs =
      *base::JSONReader::ReadDict(R"({
    "bookmark_bar": {"show_on_all_tabs": true},
    "default_search_provider_data": {"template_url_data": {}},
    "koan": {
      "look": {"style": "zen", "mode": "dark"},
      "compact_mode": {"enabled": true},
      "shortcuts": {"toggle-compact": "Ctrl+S"},
      "welcome_screen": {"seen": true},
      "import": {"source": {"name": "Helium"}, "pending_extensions": [1],
                 "replace_pending": true},
      "workspaces": {"list": [1], "natural_scroll": true},
      "folders": {"list": [1]},
      "containers": {"user": [1], "deleted_history": [1]},
      "space_routing": {"routes": [1], "external_links_open_in": "space"},
      "window_sync": {"state": {}, "enabled": true},
      "session": {"resumed_crashes": 2}
    }
  })",
                                  base::JSON_PARSE_RFC);
  const base::DictValue expected =
      *base::JSONReader::ReadDict(R"({
    "koan": {
      "look": {"style": "zen", "mode": "dark"},
      "compact_mode": {"enabled": true},
      "shortcuts": {"toggle-compact": "Ctrl+S"},
      "welcome_screen": {"seen": true},
      "import": {"source": {"name": "Helium"}},
      "workspaces": {"natural_scroll": true},
      "space_routing": {"external_links_open_in": "space"},
      "window_sync": {"enabled": true}
    }
  })",
                                  base::JSON_PARSE_RFC);
  EXPECT_EQ(expected, KeptPreferences(prefs));
  EXPECT_TRUE(KeptPreferences(base::DictValue()).empty());
}

// The staged folder takes the profile's place; the profile's own is kept
// beside it until the replace is done, then deleted at the next start.
TEST(KoanProfileReplaceTest, SwapsAndKeepsTheOldFolderUntilDone) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath user_data = temp.GetPath();
  Write(user_data.AppendASCII("Default/Bookmarks"), "koan's");
  // Not staged yet: a folder without its manifest does nothing.
  Write(StagedProfileDir(user_data, "Default").AppendASCII("Preferences"),
        "{}");
  EXPECT_FALSE(HasProfileReplaceManifest(user_data));
  EXPECT_EQ(ApplyReplaceResult::kNothingStaged,
            ApplyStagedProfileReplace(user_data, Noon()));
  EXPECT_EQ("koan's", Read(user_data.AppendASCII("Default/Bookmarks")));

  ASSERT_TRUE(WriteProfileReplaceManifest(user_data, "Default"));
  EXPECT_TRUE(HasProfileReplaceManifest(user_data));
  EXPECT_EQ(ApplyReplaceResult::kApplied,
            ApplyStagedProfileReplace(user_data, Noon()));
  EXPECT_FALSE(HasProfileReplaceManifest(user_data));
  EXPECT_EQ("{}", Read(user_data.AppendASCII("Default/Preferences")));
  EXPECT_FALSE(base::PathExists(user_data.AppendASCII("Default/Bookmarks")));
  const base::FilePath replaced =
      user_data.AppendASCII("Default.replaced-20261201-120000");
  EXPECT_EQ("koan's", Read(replaced.AppendASCII("Bookmarks")));
  EXPECT_FALSE(base::PathExists(StagedProfileDir(user_data, "Default")));
  EXPECT_FALSE(TakeProfileReplaceFailure(user_data));

  // Not done: the old folder stays, start after start.
  EXPECT_TRUE(TakeReplacedProfilesToDelete(user_data).empty());
  EXPECT_TRUE(TakeReplacedProfilesToDelete(user_data).empty());
  MarkProfileReplaceDone(user_data);
  EXPECT_EQ(std::vector<base::FilePath>{replaced},
            TakeReplacedProfilesToDelete(user_data));
  EXPECT_TRUE(TakeReplacedProfilesToDelete(user_data).empty());
}

// All or nothing: a swap that can't complete leaves the profile as it was,
// removes the staging and says so once.
TEST(KoanProfileReplaceTest, FailureLeavesTheProfileAsItWas) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath user_data = temp.GetPath();
  Write(user_data.AppendASCII("Default/Bookmarks"), "koan's");
  Write(StagedProfileDir(user_data, "Default").AppendASCII("Preferences"),
        "{}");
  ASSERT_TRUE(WriteProfileReplaceManifest(user_data, "Default"));
  // The staged folder gone before the start (e.g. deleted by hand).
  ASSERT_TRUE(
      base::DeletePathRecursively(StagedProfileDir(user_data, "Default")));
  EXPECT_EQ(ApplyReplaceResult::kFailed,
            ApplyStagedProfileReplace(user_data, Noon()));
  EXPECT_EQ("koan's", Read(user_data.AppendASCII("Default/Bookmarks")));
  EXPECT_FALSE(HasProfileReplaceManifest(user_data));
  EXPECT_TRUE(TakeProfileReplaceFailure(user_data));
  EXPECT_FALSE(TakeProfileReplaceFailure(user_data));
  // Nothing to apply at the next start.
  EXPECT_EQ(ApplyReplaceResult::kNothingStaged,
            ApplyStagedProfileReplace(user_data, Noon()));
}

// Only a plain folder name of "User Data" is ever staged or swapped.
TEST(KoanProfileReplaceTest, OnlyPlainProfileNames) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath user_data = temp.GetPath();
  for (const char* name : {"", "..", "a/b", "."}) {
    EXPECT_FALSE(WriteProfileReplaceManifest(user_data, name)) << name;
  }
  // A manifest naming something else (written by hand) does nothing but
  // fail.
  Write(user_data.AppendASCII("KoanProfileReplace.json"),
        R"({"profile": "../elsewhere"})");
  EXPECT_EQ(ApplyReplaceResult::kFailed,
            ApplyStagedProfileReplace(user_data, Noon()));
}

// "Restore my previous Koan data": the import after a replace failed, so the
// replaced folder comes back, all or nothing; the fresh profile is kept,
// done, and goes at the next start.
TEST(KoanProfileReplaceTest, RestoresThePreviousProfile) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath user_data = temp.GetPath();
  // Nothing replaced: nothing to restore.
  EXPECT_FALSE(WriteProfileRestoreManifest(user_data, "Default"));
  Write(user_data.AppendASCII("Default/Bookmarks"), "koan's");
  Write(StagedProfileDir(user_data, "Default").AppendASCII("Preferences"),
        "fresh");
  ASSERT_TRUE(WriteProfileReplaceManifest(user_data, "Default"));
  ASSERT_EQ(ApplyReplaceResult::kApplied,
            ApplyStagedProfileReplace(user_data, Noon()));
  const base::FilePath replaced =
      user_data.AppendASCII("Default.replaced-20261201-120000");

  // The restore, staged, then applied at a later start.
  ASSERT_TRUE(WriteProfileRestoreManifest(user_data, "Default"));
  EXPECT_TRUE(HasProfileReplaceManifest(user_data));
  base::Time later;
  ASSERT_TRUE(base::Time::FromUTCString("1 Dec 2026 12:05:00", &later));
  EXPECT_EQ(ApplyReplaceResult::kApplied,
            ApplyStagedProfileReplace(user_data, later));
  EXPECT_EQ("koan's", Read(user_data.AppendASCII("Default/Bookmarks")));
  EXPECT_FALSE(base::PathExists(replaced));
  const base::FilePath fresh =
      user_data.AppendASCII("Default.replaced-20261201-120500");
  EXPECT_EQ("fresh", Read(fresh.AppendASCII("Preferences")));
  EXPECT_FALSE(TakeProfileReplaceFailure(user_data));
  // The fresh profile goes at the next start; nothing left to restore.
  EXPECT_EQ(std::vector<base::FilePath>{fresh},
            TakeReplacedProfilesToDelete(user_data));
  EXPECT_FALSE(WriteProfileRestoreManifest(user_data, "Default"));
}

// A restore whose folder is gone (deleted by hand) changes nothing, says so,
// and never removes anything; a replace that is done can't be restored.
TEST(KoanProfileReplaceTest, RestoreFailureLeavesTheProfileAsItWas) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath user_data = temp.GetPath();
  Write(user_data.AppendASCII("Default/Bookmarks"), "koan's");
  Write(StagedProfileDir(user_data, "Default").AppendASCII("Preferences"),
        "fresh");
  ASSERT_TRUE(WriteProfileReplaceManifest(user_data, "Default"));
  ASSERT_EQ(ApplyReplaceResult::kApplied,
            ApplyStagedProfileReplace(user_data, Noon()));
  const base::FilePath replaced =
      user_data.AppendASCII("Default.replaced-20261201-120000");
  ASSERT_TRUE(WriteProfileRestoreManifest(user_data, "Default"));
  ASSERT_TRUE(base::DeletePathRecursively(replaced));
  EXPECT_EQ(ApplyReplaceResult::kFailed,
            ApplyStagedProfileReplace(user_data, Noon()));
  EXPECT_EQ("fresh", Read(user_data.AppendASCII("Default/Preferences")));
  EXPECT_TRUE(TakeProfileReplaceFailure(user_data));

  // Another replace, then done: its folder is no longer offered.
  Write(StagedProfileDir(user_data, "Default").AppendASCII("Preferences"),
        "fresher");
  ASSERT_TRUE(WriteProfileReplaceManifest(user_data, "Default"));
  base::Time later;
  ASSERT_TRUE(base::Time::FromUTCString("1 Dec 2026 12:10:00", &later));
  ASSERT_EQ(ApplyReplaceResult::kApplied,
            ApplyStagedProfileReplace(user_data, later));
  MarkProfileReplaceDone(user_data);
  EXPECT_FALSE(WriteProfileRestoreManifest(user_data, "Default"));
}

// With Koan's real profiles (#758): each Koan profile's folder is swapped
// in the same go as the host's; one whose folder is gone just gets the
// staged one. Done, every replaced folder goes.
TEST(KoanProfileReplaceTest, ReplacesEveryKoanProfile) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath user_data = temp.GetPath();
  Write(user_data.AppendASCII("Default/Bookmarks"), "koan's");
  Write(user_data.AppendASCII("Profile 1/Bookmarks"), "work's");
  const std::vector<std::string> others = {"Profile 1", "Profile 2"};
  for (const char* profile : {"Default", "Profile 1", "Profile 2"}) {
    Write(StagedProfileDir(user_data, profile).AppendASCII("Fresh"), profile);
  }
  // A staged folder missing: no manifest.
  EXPECT_FALSE(WriteProfileReplaceManifest(
      user_data, "Default",
      std::vector<std::string>{"Profile 1", "Profile 3"}));
  EXPECT_FALSE(WriteProfileReplaceManifest(
      user_data, "Default", std::vector<std::string>{"../Profile 1"}));
  ASSERT_TRUE(WriteProfileReplaceManifest(user_data, "Default", others));
  EXPECT_EQ(ApplyReplaceResult::kApplied,
            ApplyStagedProfileReplace(user_data, Noon()));
  for (const char* profile : {"Default", "Profile 1", "Profile 2"}) {
    EXPECT_EQ(profile,
              Read(user_data.AppendASCII(profile).AppendASCII("Fresh")));
    EXPECT_FALSE(base::PathExists(StagedProfileDir(user_data, profile)));
  }
  const base::FilePath default_replaced =
      user_data.AppendASCII("Default.replaced-20261201-120000");
  const base::FilePath work_replaced =
      user_data.AppendASCII("Profile 1.replaced-20261201-120000");
  EXPECT_EQ("koan's", Read(default_replaced.AppendASCII("Bookmarks")));
  EXPECT_EQ("work's", Read(work_replaced.AppendASCII("Bookmarks")));
  EXPECT_FALSE(base::PathExists(
      user_data.AppendASCII("Profile 2.replaced-20261201-120000")));

  EXPECT_TRUE(TakeReplacedProfilesToDelete(user_data).empty());
  MarkProfileReplaceDone(user_data);
  EXPECT_EQ((std::vector<base::FilePath>{default_replaced, work_replaced}),
            TakeReplacedProfilesToDelete(user_data));
}

// All or nothing across the profiles: a Koan profile's staged folder gone
// before the start leaves every profile as it was and removes the staging.
TEST(KoanProfileReplaceTest, KoanProfileFailureLeavesAllAsTheyWere) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath user_data = temp.GetPath();
  Write(user_data.AppendASCII("Default/Bookmarks"), "koan's");
  Write(user_data.AppendASCII("Profile 1/Bookmarks"), "work's");
  const std::vector<std::string> others = {"Profile 1"};
  for (const char* profile : {"Default", "Profile 1"}) {
    Write(StagedProfileDir(user_data, profile).AppendASCII("Fresh"), profile);
  }
  ASSERT_TRUE(WriteProfileReplaceManifest(user_data, "Default", others));
  ASSERT_TRUE(
      base::DeletePathRecursively(StagedProfileDir(user_data, "Profile 1")));
  EXPECT_EQ(ApplyReplaceResult::kFailed,
            ApplyStagedProfileReplace(user_data, Noon()));
  EXPECT_EQ("koan's", Read(user_data.AppendASCII("Default/Bookmarks")));
  EXPECT_EQ("work's", Read(user_data.AppendASCII("Profile 1/Bookmarks")));
  EXPECT_FALSE(base::PathExists(StagedProfileDir(user_data, "Default")));
  EXPECT_TRUE(TakeProfileReplaceFailure(user_data));
  EXPECT_TRUE(TakeReplacedProfilesToDelete(user_data).empty());
}

// A swap that fails midway (a Koan profile's place taken by a file the
// staged folder can't replace) undoes the swaps made before it: the host's
// own folder is back, every staged folder goes, the file is left alone.
TEST(KoanProfileReplaceTest, UndoesEarlierSwapsWhenOneFails) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath user_data = temp.GetPath();
  Write(user_data.AppendASCII("Default/Bookmarks"), "koan's");
  Write(user_data.AppendASCII("Profile 1"), "a file");
  const std::vector<std::string> others = {"Profile 1"};
  for (const char* profile : {"Default", "Profile 1"}) {
    Write(StagedProfileDir(user_data, profile).AppendASCII("Fresh"), profile);
  }
  ASSERT_TRUE(WriteProfileReplaceManifest(user_data, "Default", others));
  EXPECT_EQ(ApplyReplaceResult::kFailed,
            ApplyStagedProfileReplace(user_data, Noon()));
  EXPECT_EQ("koan's", Read(user_data.AppendASCII("Default/Bookmarks")));
  EXPECT_FALSE(base::PathExists(user_data.AppendASCII("Default/Fresh")));
  EXPECT_EQ("a file", Read(user_data.AppendASCII("Profile 1")));
  EXPECT_FALSE(base::PathExists(StagedProfileDir(user_data, "Default")));
  EXPECT_FALSE(base::PathExists(StagedProfileDir(user_data, "Profile 1")));
  EXPECT_FALSE(base::PathExists(
      user_data.AppendASCII("Default.replaced-20261201-120000")));
  EXPECT_TRUE(TakeProfileReplaceFailure(user_data));
}

// "Restore my previous Koan data" with real profiles: the host's and each
// Koan profile's replaced folder come back together; the fresh ones go at
// the next start.
TEST(KoanProfileReplaceTest, RestoresEveryKoanProfile) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath user_data = temp.GetPath();
  Write(user_data.AppendASCII("Default/Bookmarks"), "koan's");
  Write(user_data.AppendASCII("Profile 1/Bookmarks"), "work's");
  const std::vector<std::string> others = {"Profile 1"};
  for (const char* profile : {"Default", "Profile 1"}) {
    Write(StagedProfileDir(user_data, profile).AppendASCII("Fresh"), profile);
  }
  ASSERT_TRUE(WriteProfileReplaceManifest(user_data, "Default", others));
  ASSERT_EQ(ApplyReplaceResult::kApplied,
            ApplyStagedProfileReplace(user_data, Noon()));

  ASSERT_TRUE(WriteProfileRestoreManifest(user_data, "Default", others));
  base::Time later;
  ASSERT_TRUE(base::Time::FromUTCString("1 Dec 2026 12:05:00", &later));
  EXPECT_EQ(ApplyReplaceResult::kApplied,
            ApplyStagedProfileReplace(user_data, later));
  EXPECT_EQ("koan's", Read(user_data.AppendASCII("Default/Bookmarks")));
  EXPECT_EQ("work's", Read(user_data.AppendASCII("Profile 1/Bookmarks")));
  EXPECT_FALSE(base::PathExists(
      user_data.AppendASCII("Profile 1.replaced-20261201-120000")));
  const base::FilePath default_fresh =
      user_data.AppendASCII("Default.replaced-20261201-120500");
  const base::FilePath work_fresh =
      user_data.AppendASCII("Profile 1.replaced-20261201-120500");
  EXPECT_EQ("Profile 1", Read(work_fresh.AppendASCII("Fresh")));
  EXPECT_EQ((std::vector<base::FilePath>{default_fresh, work_fresh}),
            TakeReplacedProfilesToDelete(user_data));
  EXPECT_FALSE(WriteProfileRestoreManifest(user_data, "Default", others));
}

}  // namespace koan::importer
