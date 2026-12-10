// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/importer/koan_chromium_reader.h"

#include <string>
#include <vector>

#include "base/files/file.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "build/build_config.h"
#include "components/user_data_importer/common/importer_type.h"
#include "sql/database.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace koan::importer {
namespace {

using user_data_importer::ImportedBookmarkEntry;

constexpr char kBookmarks[] = R"json({
  "roots": {
    "bookmark_bar": {"type": "folder", "name": "Bookmarks bar", "children": [
      {"type": "url", "name": "Example", "url": "https://example.com/",
       "date_added": "13300000000000000"},
      {"type": "folder", "name": "Work", "children": [
        {"type": "url", "name": "Docs", "url": "https://docs.example/"},
        {"type": "folder", "name": "Deep", "children": [
          {"type": "url", "name": "Deeper", "url": "https://deep.example/"}
        ]}
      ]},
      {"type": "folder", "name": "Empty", "children": []},
      {"type": "url", "name": "Script", "url": "javascript:alert(1)"}
    ]},
    "other": {"type": "folder", "name": "Other bookmarks", "children": [
      {"type": "url", "name": "Other", "url": "https://other.example/"}
    ]},
    "synced": {"type": "folder", "name": "Mobile bookmarks", "children": [
      {"type": "url", "name": "Phone", "url": "https://phone.example/"}
    ]}
  },
  "version": 1
})json";

std::vector<std::u16string> Path(std::initializer_list<const char16_t*> p) {
  std::vector<std::u16string> path;
  for (const char16_t* part : p) {
    path.emplace_back(part);
  }
  return path;
}

TEST(KoanChromiumReaderTest, BookmarksKeepTheirFolders) {
  const std::vector<ImportedBookmarkEntry> entries =
      ParseBookmarksJson(kBookmarks);
  ASSERT_EQ(6u, entries.size());

  EXPECT_EQ(GURL("https://example.com/"), entries[0].url);
  EXPECT_TRUE(entries[0].in_toolbar);
  EXPECT_EQ(Path({u"Bookmarks bar"}), entries[0].path);
  EXPECT_EQ(base::Time::FromDeltaSinceWindowsEpoch(
                base::Microseconds(13300000000000000)),
            entries[0].creation_time);

  EXPECT_EQ(u"Docs", entries[1].title);
  EXPECT_EQ(Path({u"Bookmarks bar", u"Work"}), entries[1].path);
  EXPECT_EQ(Path({u"Bookmarks bar", u"Work", u"Deep"}), entries[2].path);

  EXPECT_TRUE(entries[3].is_folder);
  EXPECT_EQ(u"Empty", entries[3].title);
  EXPECT_EQ(Path({u"Bookmarks bar"}), entries[3].path);

  // "Other bookmarks" has no folder of its own; mobile ones do.
  EXPECT_EQ(GURL("https://other.example/"), entries[4].url);
  EXPECT_FALSE(entries[4].in_toolbar);
  EXPECT_TRUE(entries[4].path.empty());
  EXPECT_EQ(Path({u"Mobile bookmarks"}), entries[5].path);
}

TEST(KoanChromiumReaderTest, BrokenBookmarksGiveNothing) {
  EXPECT_TRUE(ParseBookmarksJson("").empty());
  EXPECT_TRUE(ParseBookmarksJson("{").empty());
  EXPECT_TRUE(ParseBookmarksJson(R"({"roots": 3})").empty());
  EXPECT_TRUE(ParseBookmarksJson(R"({"roots": {"other": {}}})").empty());
}

TEST(KoanChromiumReaderTest, DeepFoldersAreCut) {
  std::string json = R"({"type": "url", "name": "x", "url": "https://x/"})";
  for (int i = 0; i < 40; ++i) {
    json = R"({"type": "folder", "name": "f", "children": [)" + json + "]}";
  }
  json = R"({"roots": {"other": {"children": [)" + json + "]}}}";
  EXPECT_TRUE(ParseBookmarksJson(json).empty());
}

TEST(KoanChromiumReaderTest, LocalStateOrdersProfiles) {
  const std::vector<ChromiumProfileDir> dirs = ParseLocalState(R"({
    "profile": {
      "last_used": "Profile 2",
      "profiles_order": ["Default", "Profile 2", "Profile 1"],
      "info_cache": {
        "Default": {"name": "Personal"},
        "Profile 1": {"name": "Work"},
        "Profile 2": {"name": "School"},
        "Profile 3": {"name": "Unordered"},
        "../escape": {"name": "Bad"}
      }
    }
  })");
  ASSERT_EQ(4u, dirs.size());
  EXPECT_EQ("Profile 2", dirs[0].dir);
  EXPECT_EQ(u"School", dirs[0].name);
  EXPECT_EQ("Default", dirs[1].dir);
  EXPECT_EQ("Profile 1", dirs[2].dir);
  EXPECT_EQ("Profile 3", dirs[3].dir);
}

TEST(KoanChromiumReaderTest, NoLocalStateMeansDefault) {
  const std::vector<ChromiumProfileDir> dirs = ParseLocalState("");
  ASSERT_EQ(1u, dirs.size());
  EXPECT_EQ("Default", dirs[0].dir);
}

class KoanChromiumReaderFilesTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(home_.CreateUniqueTempDir());
    ASSERT_TRUE(temp_.CreateUniqueTempDir());
  }

  // Where ReadHistory() makes its copy (Koan's profile folder in the
  // browser).
  const base::FilePath& Temp() const { return temp_.GetPath(); }

  base::FilePath Write(const std::string& relative,
                       const std::string& contents) {
    const base::FilePath path = home_.GetPath().AppendASCII(relative);
    EXPECT_TRUE(base::CreateDirectory(path.DirName()));
    EXPECT_TRUE(base::WriteFile(path, contents));
    return path;
  }

  base::FilePath MakeHistory(const std::string& relative) {
    const base::FilePath path = home_.GetPath().AppendASCII(relative);
    EXPECT_TRUE(base::CreateDirectory(path.DirName()));
    sql::Database db(sql::Database::Tag("FirefoxImporter"));
    EXPECT_TRUE(db.Open(path));
    EXPECT_TRUE(db.Execute(
        "CREATE TABLE urls(id INTEGER PRIMARY KEY, url LONGVARCHAR, "
        "title LONGVARCHAR, visit_count INTEGER, typed_count INTEGER, "
        "last_visit_time INTEGER, hidden INTEGER)"));
    EXPECT_TRUE(db.Execute(
        "INSERT INTO urls(url, title, visit_count, typed_count, "
        "last_visit_time, hidden) VALUES "
        "('https://a.example/', 'A', 5, 2, 13300000000000000, 0), "
        "('chrome://settings/', 'Settings', 1, 0, 13300000000000000, 0), "
        "('https://never.example/', 'Never', 0, 0, 0, 0), "
        "('file:///tmp/x.html', 'X', 1, 0, 13300000000000001, 1)"));
    return path;
  }

  base::ScopedTempDir home_;
  base::ScopedTempDir temp_;
};

TEST_F(KoanChromiumReaderFilesTest, HistoryFromACopy) {
  const base::FilePath history = MakeHistory("History");
  std::string before;
  ASSERT_TRUE(base::ReadFileToString(history, &before));

  const auto rows = ReadHistory(history, Temp());
  ASSERT_EQ(2u, rows.size());
  EXPECT_EQ(GURL("https://a.example/"), rows[0].url);
  EXPECT_EQ(u"A", rows[0].title);
  EXPECT_EQ(5, rows[0].visit_count);
  EXPECT_EQ(2, rows[0].typed_count);
  EXPECT_EQ(base::Time::FromDeltaSinceWindowsEpoch(
                base::Microseconds(13300000000000000)),
            rows[0].last_visit);
  EXPECT_FALSE(rows[0].hidden);
  EXPECT_EQ(GURL("file:///tmp/x.html"), rows[1].url);
  EXPECT_TRUE(rows[1].hidden);

  // The source file is untouched.
  std::string after;
  ASSERT_TRUE(base::ReadFileToString(history, &after));
  EXPECT_EQ(before, after);
}

TEST_F(KoanChromiumReaderFilesTest, MissingOrBrokenHistoryGivesNothing) {
  EXPECT_TRUE(ReadHistory(home_.GetPath().AppendASCII("none"), Temp()).empty());
  EXPECT_TRUE(ReadHistory(Write("History", "not sqlite"), Temp()).empty());
}

TEST_F(KoanChromiumReaderFilesTest, HistoryCopyIsMadeInTheGivenFolder) {
  const base::FilePath history = MakeHistory("History");
  EXPECT_EQ(2u, ReadHistory(history, Temp()).size());
  // The copy was made there and is gone again.
  EXPECT_TRUE(base::IsDirectoryEmpty(Temp()));
  // No folder to copy into: nothing.
  EXPECT_TRUE(
      ReadHistory(history, home_.GetPath().AppendASCII("missing")).empty());
}

TEST_F(KoanChromiumReaderFilesTest, SymbolicLinksAreNotRead) {
  const base::FilePath history = MakeHistory("real/History");
  const base::FilePath bookmarks = Write("real/Bookmarks", kBookmarks);
  const base::FilePath dir = home_.GetPath().AppendASCII("p");
  ASSERT_TRUE(base::CreateDirectory(dir));
  ASSERT_TRUE(base::CreateSymbolicLink(history, dir.AppendASCII("History")));
  ASSERT_TRUE(
      base::CreateSymbolicLink(bookmarks, dir.AppendASCII("Bookmarks")));

  EXPECT_TRUE(ReadHistory(dir.AppendASCII("History"), Temp()).empty());
  ChromiumProfileData data = ReadChromiumProfile(
      dir, user_data_importer::FAVORITES | user_data_importer::HISTORY, Temp());
  EXPECT_TRUE(data.bookmarks.empty());
  EXPECT_TRUE(data.history.empty());
}

TEST_F(KoanChromiumReaderFilesTest, HistoryOverTwoGibIsNotRead) {
  // A sparse file: the size is set, nothing is written.
  const base::FilePath history = Write("big/History", "");
  {
    base::File file(history, base::File::FLAG_OPEN | base::File::FLAG_WRITE);
    ASSERT_TRUE(file.IsValid());
    ASSERT_TRUE(file.SetLength(int64_t{2} * 1024 * 1024 * 1024 + 1));
  }
  EXPECT_TRUE(ReadHistory(history, Temp()).empty());
  EXPECT_TRUE(base::IsDirectoryEmpty(Temp()));
  EXPECT_TRUE(ReadChromiumProfile(history.DirName(),
                                  user_data_importer::HISTORY, Temp())
                  .history.empty());
}

TEST_F(KoanChromiumReaderFilesTest, LeftoverCopiesAreDeleted) {
  // A copy an import killed halfway left, with its journal.
  const base::FilePath leftover = Temp().AppendASCII(".koan-import-a1b2c3");
  ASSERT_TRUE(base::CreateDirectory(leftover));
  ASSERT_TRUE(base::WriteFile(leftover.AppendASCII("History"), "partial"));
  ASSERT_TRUE(
      base::WriteFile(leftover.AppendASCII("History-journal"), "partial"));
  // Nothing else in the folder is touched: other names, a file with the
  // prefix, and a link with the prefix to a folder elsewhere.
  const base::FilePath chromium =
      Temp().AppendASCII(".org.chromium.Chromium.x");
  const base::FilePath unhidden = Temp().AppendASCII("koan-import-x");
  const base::FilePath near = Temp().AppendASCII(".koan-importx");
  const base::FilePath file = Temp().AppendASCII(".koan-import-file");
  const base::FilePath link = Temp().AppendASCII(".koan-import-link");
  const base::FilePath target = home_.GetPath().AppendASCII("elsewhere");
  for (const base::FilePath& dir : {chromium, unhidden, near, target}) {
    ASSERT_TRUE(base::CreateDirectory(dir));
    ASSERT_TRUE(base::WriteFile(dir.AppendASCII("keep"), "keep"));
  }
  ASSERT_TRUE(base::WriteFile(file, "keep"));
  ASSERT_TRUE(base::CreateSymbolicLink(target, link));

  Write("p/Bookmarks", kBookmarks);
  const base::FilePath history = MakeHistory("p/History");
  ChromiumProfileData data = ReadChromiumProfile(
      history.DirName(),
      user_data_importer::FAVORITES | user_data_importer::HISTORY, Temp());
  EXPECT_EQ(6u, data.bookmarks.size());
  EXPECT_EQ(2u, data.history.size());

  EXPECT_FALSE(base::PathExists(leftover));
  for (const base::FilePath& dir : {chromium, unhidden, near, target}) {
    EXPECT_TRUE(base::PathExists(dir.AppendASCII("keep"))) << dir;
  }
  EXPECT_TRUE(base::PathExists(file));
  EXPECT_TRUE(base::IsLink(link));
  // This import's own copy is gone again too.
  int left = 0;
  base::FileEnumerator all(Temp(), /*recursive=*/false,
                           base::FileEnumerator::FILES |
                               base::FileEnumerator::DIRECTORIES |
                               base::FileEnumerator::SHOW_SYM_LINKS);
  for (base::FilePath p = all.Next(); !p.empty(); p = all.Next()) {
    ++left;
  }
  EXPECT_EQ(5, left);
}

#if !BUILDFLAG(IS_MAC)
TEST_F(KoanChromiumReaderFilesTest, DetectsLinuxBrowsers) {
  // Chrome with two profiles, one of them with nothing to import.
  Write(".config/google-chrome/Local State", R"({"profile": {
    "last_used": "Profile 1",
    "info_cache": {"Default": {"name": "Personal"},
                   "Profile 1": {"name": "Work"},
                   "Profile 2": {"name": "Empty"}}}})");
  Write(".config/google-chrome/Default/Bookmarks", kBookmarks);
  MakeHistory(".config/google-chrome/Profile 1/History");
  base::CreateDirectory(
      home_.GetPath().AppendASCII(".config/google-chrome/Profile 2"));
  // Brave without Local State: Default alone.
  Write(".config/BraveSoftware/Brave-Browser/Default/Bookmarks", kBookmarks);
  // Chromium's Flatpak only.
  MakeHistory(".var/app/org.chromium.Chromium/config/chromium/Default/History");
  // Chrome's Flatpak too.
  Write(".var/app/com.google.Chrome/config/google-chrome/Default/Bookmarks",
        kBookmarks);
  // A folder that isn't a known browser.
  Write(".config/koan/Default/Bookmarks", kBookmarks);

  const auto sources = DetectChromiumSources(home_.GetPath());
  ASSERT_EQ(5u, sources.size());

  EXPECT_EQ(u"Google Chrome", sources[0].importer_name);
  EXPECT_EQ(u"Work", sources[0].profile);
  EXPECT_EQ(user_data_importer::HISTORY, sources[0].services_supported);
  EXPECT_EQ(user_data_importer::TYPE_UNKNOWN, sources[0].importer_type);
  EXPECT_TRUE(IsChromiumSource(sources[0]));
  EXPECT_EQ(u"Personal", sources[1].profile);
  EXPECT_EQ(user_data_importer::FAVORITES, sources[1].services_supported);
  EXPECT_EQ(home_.GetPath().AppendASCII(".config/google-chrome/Default"),
            sources[1].source_path);

  EXPECT_EQ(u"Google Chrome (Flatpak)", sources[2].importer_name);
  EXPECT_TRUE(sources[2].profile.empty());

  EXPECT_EQ(u"Chromium", sources[3].importer_name);
  EXPECT_TRUE(sources[3].profile.empty());
  EXPECT_EQ(u"Brave", sources[4].importer_name);

  user_data_importer::SourceProfile firefox;
  firefox.importer_type = user_data_importer::TYPE_FIREFOX;
  firefox.source_path = home_.GetPath();
  EXPECT_FALSE(IsChromiumSource(firefox));
}
#else
TEST_F(KoanChromiumReaderFilesTest, DetectsMacBrowsers) {
  Write("Library/Application Support/Google/Chrome/Default/Bookmarks",
        kBookmarks);
  MakeHistory(
      "Library/Application Support/BraveSoftware/Brave-Browser/Default/"
      "History");
  // A Linux folder means nothing on the Mac.
  Write(".config/chromium/Default/Bookmarks", kBookmarks);

  const auto sources = DetectChromiumSources(home_.GetPath());
  ASSERT_EQ(2u, sources.size());
  EXPECT_EQ(u"Google Chrome", sources[0].importer_name);
  EXPECT_EQ(home_.GetPath().AppendASCII(
                "Library/Application Support/Google/Chrome/Default"),
            sources[0].source_path);
  EXPECT_EQ(user_data_importer::FAVORITES, sources[0].services_supported);
  EXPECT_EQ(u"Brave", sources[1].importer_name);
  EXPECT_EQ(user_data_importer::HISTORY, sources[1].services_supported);
}
#endif

TEST_F(KoanChromiumReaderFilesTest, ReadsOnlyTheItemsAsked) {
  Write("p/Bookmarks", kBookmarks);
  MakeHistory("p/History");
  const base::FilePath dir = home_.GetPath().AppendASCII("p");

  ChromiumProfileData all = ReadChromiumProfile(
      dir, user_data_importer::FAVORITES | user_data_importer::HISTORY, Temp());
  EXPECT_EQ(6u, all.bookmarks.size());
  EXPECT_EQ(2u, all.history.size());

  ChromiumProfileData bookmarks =
      ReadChromiumProfile(dir, user_data_importer::FAVORITES, Temp());
  EXPECT_EQ(6u, bookmarks.bookmarks.size());
  EXPECT_TRUE(bookmarks.history.empty());
}

}  // namespace
}  // namespace koan::importer
