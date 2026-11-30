// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// Folders that come from outside the UI (session data, prefs, the window-sync
// state; a hand edit or a damaged file can hold anything) are limited to what
// the UI makes: #675, where a chain of 100 000 folders in the window-sync
// state overflowed the stack at every start.

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/json/json_writer.h"
#include "base/path_service.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/run_until.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/chrome_constants.h"
#include "chrome/common/chrome_paths.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/test/browser_test.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/ui/views/koan_folder_controller.h"
#include "koan/browser/ui/views/koan_window_sync.h"
#include "koan/browser/window_sync/koan_window_sync_model.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "ui/views/widget/widget.h"

namespace koan {

namespace {

constexpr int kChain = 100000;

std::string Token(int i) {
  return "w" + base::NumberToString(i);
}

// Session data (KoanFolderController::Serialize()) for `count` folders, each
// in the one before it (`nested`) or all at the top.
std::string SessionData(int count, bool nested) {
  base::ListValue list;
  for (int i = 0; i < count; ++i) {
    base::DictValue folder;
    folder.Set("token", Token(i));
    folder.Set("name", "W" + base::NumberToString(i));
    folder.Set("collapsed", false);
    if (nested && i) {
      folder.Set("parent", Token(i - 1));
    }
    folder.Set("space", 0);
    list.Append(std::move(folder));
  }
  return base::WriteJson(list).value_or(std::string());
}

// The window's folders in its one Space, once there are `count`.
[[nodiscard]] bool WaitForFolders(BrowserWindowInterface* browser,
                                  size_t count) {
  KoanFolderController* folders = KoanFolderController::FromBrowser(browser);
  return folders && base::test::RunUntil([&] {
           return folders->GetFolders(folders->GetActiveSpace()).size() ==
                  count;
         });
}

// What the UI makes: at most kMaxFolders, nested at most kMaxDepth deep. Lays
// the window out (the sidebar's rows for each folder) on the way.
void ExpectLimited(BrowserWindowInterface* browser) {
  KoanFolderController* folders = KoanFolderController::FromBrowser(browser);
  ASSERT_TRUE(folders);
  BrowserView::GetBrowserViewForBrowser(browser)
      ->GetWidget()
      ->LayoutRootViewIfNecessary();
  const std::vector<KoanFolderController::Entry> entries =
      folders->GetFolders(folders->GetActiveSpace());
  EXPECT_LE(entries.size(), KoanFolderController::kMaxFolders);
  for (const KoanFolderController::Entry& entry : entries) {
    EXPECT_LT(entry.depth, KoanFolderController::kMaxDepth);
    EXPECT_EQ(entry.depth, folders->GetDepth(entry.id));
  }
}

}  // namespace

using KoanFolderLimitsBrowserTest = InProcessBrowserTest;

// A chain from the window's session (Restore()) comes back as the UI would
// have nested it: five levels, the rest next to the deepest, and at most
// kMaxFolders.
IN_PROC_BROWSER_TEST_F(KoanFolderLimitsBrowserTest, DeepChainFromTheSession) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  KoanFolderController* folders = KoanFolderController::FromBrowser(browser());
  ASSERT_TRUE(folders);
  folders->Restore(SessionData(kChain, /*nested=*/true));
  ASSERT_TRUE(WaitForFolders(browser(), KoanFolderController::kMaxFolders));
  ExpectLimited(browser());
  const std::vector<KoanFolderController::Entry> entries =
      folders->GetFolders(folders->GetActiveSpace());
  for (size_t i = 0; i < entries.size(); ++i) {
    EXPECT_EQ(Token(static_cast<int>(i)),
              folders->GetFolder(entries[i].id)->token);
    EXPECT_EQ(
        std::min(static_cast<int>(i), KoanFolderController::kMaxDepth - 1),
        entries[i].depth);
  }
}

IN_PROC_BROWSER_TEST_F(KoanFolderLimitsBrowserTest, TenThousandFlatFolders) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  KoanFolderController* folders = KoanFolderController::FromBrowser(browser());
  ASSERT_TRUE(folders);
  folders->Restore(SessionData(10000, /*nested=*/false));
  ASSERT_TRUE(WaitForFolders(browser(), KoanFolderController::kMaxFolders));
  ExpectLimited(browser());
  // No more can be made.
  EXPECT_EQ(0, folders->CreateFolder({}, 0, folders->GetActiveSpace(), u"More",
                                     /*rename=*/false));
}

// Window sync never makes a folder its own parent, through any number of
// steps.
IN_PROC_BROWSER_TEST_F(KoanFolderLimitsBrowserTest, SyncedCycleIsRefused) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  KoanFolderController* folders = KoanFolderController::FromBrowser(browser());
  ASSERT_TRUE(folders);
  const tab_groups::TabGroupId space = *folders->GetActiveSpace();
  const int a = folders->AddSyncedFolder("a", u"A", false, 0, space);
  const int b = folders->AddSyncedFolder("b", u"B", false, a, space);
  const int c = folders->AddSyncedFolder("c", u"C", false, b, space);
  folders->UpdateSyncedFolder(a, u"A", false, c, space);
  folders->UpdateSyncedFolder(b, u"B", false, b, space);
  EXPECT_EQ(0, folders->GetFolder(a)->parent);
  EXPECT_EQ(a, folders->GetFolder(b)->parent);
  EXPECT_EQ(3u, folders->GetFolders(space).size());
  ExpectLimited(browser());
}

// The crash path: a synced window takes the window-sync state's folders
// (KoanWindowSync::Flush() -> ApplyItems() -> ApplyFolders()).
IN_PROC_BROWSER_TEST_F(KoanFolderLimitsBrowserTest, DeepChainFromWindowSync) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  window_sync::WindowSyncModel& model =
      KoanWindowSync::ForProfile(browser()->GetProfile())->model();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return model.seeded() && model.spaces().size() == 1; }));
  std::vector<window_sync::FolderRecord> chain;
  for (int i = 0; i < kChain; ++i) {
    chain.push_back({.id = Token(i),
                     .name = u"W",
                     .space_id = model.spaces()[0].id,
                     .parent_id = i ? Token(i - 1) : std::string()});
  }
  model.SetFolders(std::move(chain));
  ASSERT_EQ(KoanFolderController::kMaxFolders, model.folders().size());

  BrowserWindowInterface* other = CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(WaitForSpaceCount(other, 1));
  ASSERT_TRUE(WaitForFolders(other, KoanFolderController::kMaxFolders));
  ExpectLimited(other);
}

// Folders the UI makes (five levels at most) reach another window exactly as
// they are.
IN_PROC_BROWSER_TEST_F(KoanFolderLimitsBrowserTest, NormalFoldersAreUnchanged) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  KoanFolderController* folders = KoanFolderController::FromBrowser(browser());
  ASSERT_TRUE(folders);
  int parent = 0;
  for (int i = 0; i < KoanFolderController::kMaxDepth; ++i) {
    parent = folders->CreateFolder({}, parent, folders->GetActiveSpace(),
                                   base::NumberToString16(i),
                                   /*rename=*/false);
  }
  folders->CreateFolder({}, 0, folders->GetActiveSpace(), u"Top",
                        /*rename=*/false);
  const std::vector<KoanFolderController::Entry> here =
      folders->GetFolders(folders->GetActiveSpace());
  ASSERT_EQ(6u, here.size());

  BrowserWindowInterface* other = CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(WaitForSpaceCount(other, 1));
  ASSERT_TRUE(WaitForFolders(other, here.size()));
  KoanFolderController* there = KoanFolderController::FromBrowser(other);
  const std::vector<KoanFolderController::Entry> entries =
      there->GetFolders(there->GetActiveSpace());
  for (size_t i = 0; i < here.size(); ++i) {
    EXPECT_EQ(here[i].depth, entries[i].depth);
    EXPECT_EQ(folders->GetFolder(here[i].id)->token,
              there->GetFolder(entries[i].id)->token);
    EXPECT_EQ(folders->GetFolder(here[i].id)->name,
              there->GetFolder(entries[i].id)->name);
  }
}

// The report's repro: Preferences with a chain of 100 000 folders in the
// window-sync state and in the stored folders, in the profile's one stored
// Space, and no session. Koan starts, with the folders limited.
class KoanFolderLimitsStartupBrowserTest : public InProcessBrowserTest {
 protected:
  bool SetUpUserDataDirectory() override {
    base::FilePath user_data;
    if (!base::PathService::Get(chrome::DIR_USER_DATA, &user_data)) {
      return false;
    }
    const base::FilePath profile =
        user_data.AppendASCII(chrome::kInitialProfile);
    if (!base::CreateDirectory(profile)) {
      return false;
    }
    base::ListValue synced;
    base::ListValue stored;
    for (int i = 0; i < kChain; ++i) {
      const std::string parent = i ? Token(i - 1) : std::string();
      synced.Append(base::DictValue()
                        .Set("id", Token(i))
                        .Set("name", "W")
                        .Set("collapsed", false)
                        .Set("space", "sync-space")
                        .Set("parent", parent));
      base::DictValue folder = base::DictValue()
                                   .Set("token", Token(i))
                                   .Set("name", "W")
                                   .Set("collapsed", false)
                                   .Set("space_id", "stored-space")
                                   .Set("space", 0)
                                   .Set("tabs", base::ListValue());
      if (i) {
        folder.Set("parent", parent);
      }
      stored.Append(std::move(folder));
    }
    base::DictValue prefs;
    prefs.SetByDottedPath(
        prefs::kWorkspaceList,
        base::ListValue().Append(base::DictValue()
                                     .Set("id", "stored-space")
                                     .Set("title", "Space")
                                     .Set("active", true)
                                     .Set("pinned", base::ListValue())));
    prefs.SetByDottedPath(prefs::kFolderList, std::move(stored));
    prefs.SetByDottedPath(
        prefs::kWindowSyncState,
        base::DictValue()
            .Set("spaces", base::ListValue().Append(base::DictValue()
                                                        .Set("id", "sync-space")
                                                        .Set("name", "Space")))
            .Set("folders", std::move(synced))
            .Set("items", base::ListValue()));
    const std::optional<std::string> json = base::WriteJson(prefs);
    return json &&
           base::WriteFile(profile.Append(chrome::kPreferencesFilename), *json);
  }
};

IN_PROC_BROWSER_TEST_F(KoanFolderLimitsStartupBrowserTest, StartsNormally) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  ASSERT_TRUE(WaitForFolders(browser(), KoanFolderController::kMaxFolders));
  ExpectLimited(browser());
}

}  // namespace koan
