// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_imported_tabs.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/scoped_refptr.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/task_environment.h"
#include "components/sessions/core/command_storage_backend.h"
#include "components/sessions/core/command_storage_manager.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/session_command.h"
#include "components/sessions/core/session_constants.h"
#include "components/sessions/core/session_id.h"
#include "components/sessions/core/session_service_commands.h"
#include "components/sessions/core/session_types.h"
#include "components/tab_groups/tab_group_color.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tab_groups/tab_group_visual_data.h"
#include "components/user_data_importer/common/importer_url_row.h"
#include "koan/browser/importer/koan_imported_spaces.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace koan::importer {

namespace {

using sessions::SerializedNavigationEntry;
using sessions::SessionCommand;
using sessions::SessionWindow;

SerializedNavigationEntry Navigation(int index, const char* url) {
  SerializedNavigationEntry navigation;
  navigation.set_index(index);
  navigation.set_virtual_url(GURL(url));
  navigation.set_title(base::ASCIIToUTF16(GURL(url).host()));
  return navigation;
}

// A session as a Chromium browser writes it: commands for a tab at
// `index` in `window` on `urls` (the last one current).
class SessionWriter {
 public:
  SessionID Window(
      SessionWindow::WindowType type = SessionWindow::TYPE_NORMAL) {
    const SessionID window = SessionID::NewUnique();
    commands_.push_back(sessions::CreateSetWindowTypeCommand(window, type));
    return window;
  }

  SessionID Tab(SessionID window,
                int index,
                const std::vector<const char*>& urls) {
    const SessionID tab = SessionID::NewUnique();
    commands_.push_back(sessions::CreateSetTabWindowCommand(window, tab));
    commands_.push_back(sessions::CreateSetTabIndexInWindowCommand(tab, index));
    for (size_t i = 0; i < urls.size(); ++i) {
      commands_.push_back(sessions::CreateUpdateTabNavigationCommand(
          tab, Navigation(static_cast<int>(i), urls[i])));
    }
    commands_.push_back(sessions::CreateSetSelectedNavigationIndexCommand(
        tab, static_cast<int>(urls.size()) - 1));
    return tab;
  }

  void Add(std::unique_ptr<SessionCommand> command) {
    commands_.push_back(std::move(command));
  }

  // Writes the session file (Sessions/Session_<now>, with its marker) into
  // `profile_dir` with upstream's own writer.
  void Write(const base::FilePath& profile_dir) {
    auto backend = base::MakeRefCounted<sessions::CommandStorageBackend>(
        base::SequencedTaskRunner::GetCurrentDefault(), profile_dir,
        sessions::CommandStorageManager::SessionType::kSessionRestore,
        /*encryptor=*/nullptr);
    backend->AppendCommands(std::move(commands_), /*truncate=*/true,
                            base::DoNothing());
  }

 private:
  std::vector<std::unique_ptr<SessionCommand>> commands_;
};

std::vector<std::string> Urls(const std::vector<ImportedItem>& items) {
  std::vector<std::string> urls;
  for (const ImportedItem& item : items) {
    urls.push_back(item.is_folder ? "folder " + base::UTF16ToUTF8(item.title)
                                  : item.url.spec());
  }
  return urls;
}

std::vector<base::FilePath> FilesIn(const base::FilePath& dir) {
  std::vector<base::FilePath> files;
  base::FileEnumerator it(dir, /*recursive=*/true, base::FileEnumerator::FILES);
  for (base::FilePath file = it.Next(); !file.empty(); file = it.Next()) {
    files.push_back(file);
  }
  return files;
}

class KoanImportedTabsTest : public testing::Test {
 protected:
  base::test::TaskEnvironment task_environment_;
};

// The fixture: a session with two windows (the second active), a pinned tab,
// a tab group, a tab with back history, a page Koan doesn't import and a
// popup, read through ReadOpenTabs() as the import reads another browser's.
TEST_F(KoanImportedTabsTest, ReadsLastSession) {
  base::ScopedTempDir profile;
  ASSERT_TRUE(profile.CreateUniqueTempDir());
  SessionWriter writer;
  // A window that wasn't active: its tabs come after the active one's.
  const SessionID other = writer.Window();
  writer.Tab(other, 1, {"https://other.example/"});
  const SessionID other_pinned =
      writer.Tab(other, 0, {"https://other-pinned.example/"});
  writer.Add(sessions::CreatePinnedStateCommand(other_pinned, true));
  // The active window.
  const SessionID main = writer.Window();
  const SessionID pinned = writer.Tab(main, 0, {"https://pinned.example/"});
  writer.Add(sessions::CreatePinnedStateCommand(pinned, true));
  writer.Tab(main, 1, {"https://back.example/", "https://history.example/"});
  const tab_groups::TabGroupId group = tab_groups::TabGroupId::GenerateNew();
  const tab_groups::TabGroupVisualData visual_data(
      u"Reading", tab_groups::TabGroupColorId::kBlue, /*is_collapsed=*/true);
  for (int index : {2, 3}) {
    const SessionID tab = writer.Tab(
        main, index,
        {index == 2 ? "https://group-a.example/" : "https://group-b.example/"});
    writer.Add(sessions::CreateTabGroupCommand(tab, group));
  }
  writer.Add(
      sessions::CreateTabGroupMetadataUpdateCommand(group, &visual_data));
  writer.Tab(main, 4, {"chrome://settings/"});
  writer.Tab(main, 5, {"https://selected.example/"});
  writer.Add(sessions::CreateSetSelectedTabInWindowCommand(main, 5));
  const SessionID popup = writer.Window(SessionWindow::TYPE_POPUP);
  writer.Tab(popup, 0, {"https://popup.example/"});
  writer.Add(sessions::CreateSetActiveWindowCommand(main));
  writer.Write(profile.GetPath());
  task_environment_.RunUntilIdle();
  // An older session file, which upstream's reader would delete from the
  // folder it reads.
  const base::FilePath older = profile.GetPath()
                                   .Append(sessions::kSessionsDirectory)
                                   .AppendASCII("Session_13300000000000000");
  ASSERT_TRUE(base::WriteFile(older, "SNSS"));
  const std::vector<base::FilePath> before = FilesIn(profile.GetPath());

  const std::optional<ImportedSpace> read = ReadOpenTabs(profile.GetPath());
  ASSERT_TRUE(read);
  const ImportedSpace& space = *read;

  // Both windows' pinned tabs, then the group as a folder.
  EXPECT_EQ(Urls(space.items),
            (std::vector<std::string>{"https://pinned.example/",
                                      "https://other-pinned.example/",
                                      "folder Reading"}));
  EXPECT_TRUE(space.items[2].collapsed);
  EXPECT_EQ(Urls(space.items[2].children),
            (std::vector<std::string>{"https://group-a.example/",
                                      "https://group-b.example/"}));
  // The open tabs, the active window's first, then the other window's, as
  // ordinary tabs; without chrome://settings; the selected one marked.
  EXPECT_EQ(Urls(space.tabs),
            (std::vector<std::string>{"https://history.example/",
                                      "https://selected.example/",
                                      "https://other.example/"}));
  EXPECT_FALSE(space.tabs[0].selected);
  EXPECT_TRUE(space.tabs[1].selected);
  EXPECT_FALSE(space.tabs[2].selected);
  // Its back history comes along.
  ASSERT_EQ(space.tabs[0].navigations.size(), 2u);
  EXPECT_EQ(space.tabs[0].current_navigation, 1);
  EXPECT_EQ(space.tabs[0].navigations[0].virtual_url(),
            GURL("https://back.example/"));
  EXPECT_EQ(space.tabs[0].title, u"history.example");

  // Read-only: the profile's folder is as it was.
  EXPECT_EQ(FilesIn(profile.GetPath()), before);
  EXPECT_TRUE(base::PathExists(older));
}

TEST_F(KoanImportedTabsTest, NoSession) {
  base::ScopedTempDir profile;
  ASSERT_TRUE(profile.CreateUniqueTempDir());
  EXPECT_FALSE(ReadOpenTabs(profile.GetPath()));
  // Nothing made in the profile's folder.
  EXPECT_TRUE(FilesIn(profile.GetPath()).empty());
  EXPECT_FALSE(base::DirectoryExists(
      profile.GetPath().Append(sessions::kSessionsDirectory)));
}

std::unique_ptr<SessionWindow> MakeWindow(
    const std::vector<const char*>& urls) {
  auto window = std::make_unique<SessionWindow>();
  window->window_id = SessionID::NewUnique();
  window->type = SessionWindow::TYPE_NORMAL;
  window->selected_tab_index = 0;
  for (const char* url : urls) {
    auto tab = std::make_unique<sessions::SessionTab>();
    tab->window_id = window->window_id;
    tab->navigations.push_back(Navigation(0, url));
    tab->current_navigation_index = 0;
    tab->pinned = false;
    window->tabs.push_back(std::move(tab));
  }
  return window;
}

// Without a known active window, the first is the main one; every window's
// tabs come in order as open tabs; an unnamed group is an unnamed folder.
TEST_F(KoanImportedTabsTest, Windows) {
  std::vector<std::unique_ptr<SessionWindow>> windows;
  windows.push_back(MakeWindow({"https://first.example/"}));
  windows.push_back(MakeWindow({"chrome://newtab/"}));
  windows.push_back(MakeWindow({"https://third.example/"}));
  windows.push_back(MakeWindow({"https://fourth.example/"}));
  windows[3]->tabs[0]->group = tab_groups::TabGroupId::GenerateNew();
  // A pinned tab every window shows (Helium's): once.
  for (const auto& window : windows) {
    auto tab = std::make_unique<sessions::SessionTab>();
    tab->navigations.push_back(Navigation(0, "https://everywhere.example/"));
    tab->current_navigation_index = 0;
    tab->pinned = true;
    window->tabs.insert(window->tabs.begin(), std::move(tab));
    ++window->selected_tab_index;
  }
  ImportedSpace space;
  AddOpenTabs(windows, SessionID::InvalidValue(), space);
  EXPECT_EQ(Urls(space.tabs),
            (std::vector<std::string>{"https://first.example/",
                                      "https://third.example/"}));
  EXPECT_TRUE(space.tabs[0].selected);
  EXPECT_FALSE(space.tabs[1].selected);
  EXPECT_EQ(Urls(space.items), (std::vector<std::string>{
                                   "https://everywhere.example/", "folder "}));
  EXPECT_TRUE(space.items[1].title.empty());
  EXPECT_EQ(Urls(space.items[1].children),
            std::vector<std::string>{"https://fourth.example/"});
}

// Titles the session missed come from the history (#698), for tabs in
// folders and open tabs, and their back entries; a title the session has
// stays.
TEST_F(KoanImportedTabsTest, FillsMissingTitlesFromHistory) {
  ImportedSpace space;
  ImportedItem pinned;
  pinned.url = GURL("https://pinned.example/");
  pinned.navigations.push_back(Navigation(0, "https://pinned.example/"));
  pinned.navigations[0].set_title(u"");
  ImportedItem folder;
  folder.is_folder = true;
  folder.children.push_back(pinned);
  space.items.push_back(folder);
  ImportedItem open;
  open.url = GURL("https://open.example/");
  open.title = u"Session title";
  open.navigations.push_back(Navigation(0, "https://back.example/"));
  open.navigations[0].set_title(u"");
  open.navigations.push_back(Navigation(1, "https://open.example/"));
  open.navigations[1].set_title(u"Session title");
  open.current_navigation = 1;
  space.tabs.push_back(open);

  std::vector<user_data_importer::ImporterURLRow> history;
  for (const auto& [url, title] :
       std::vector<std::pair<const char*, const char16_t*>>{
           {"https://pinned.example/", u"Pinned page"},
           {"https://back.example/", u"Back page"},
           {"https://open.example/", u"History title"}}) {
    user_data_importer::ImporterURLRow row{GURL(url)};
    row.title = title;
    history.push_back(row);
  }
  FillMissingTitles(history, space);

  const ImportedItem& filled = space.items[0].children[0];
  EXPECT_EQ(u"Pinned page", filled.title);
  EXPECT_EQ(u"Pinned page", filled.navigations[0].title());
  EXPECT_EQ(u"Session title", space.tabs[0].title);
  EXPECT_EQ(u"Back page", space.tabs[0].navigations[0].title());
  EXPECT_EQ(u"Session title", space.tabs[0].navigations[1].title());
}

}  // namespace

}  // namespace koan::importer
