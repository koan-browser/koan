// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// Closing many tabs one at a time (Clear, closing a Space, an agent's
// cleanup) adds O(N) commands to the session, not O(N^2) (#670). Upstream's
// SessionServiceBrowserHelper wrote the index, pinned state and group of
// every tab left in the window after each closed tab, so Clear of 5000 tabs
// grew the session file to 719 MB. Koan's patch of the helper syncs only the
// tabs after the closed ones, once the closes of a task are done
// (patches/chrome/browser/ui/sessions/session_service_browser_helper.cc.patch).

#include <memory>
#include <string>
#include <vector>

#include "base/run_loop.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/run_until.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_service_test_helper.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/sessions/core/command_storage_manager.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_shortcuts.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"

namespace koan {

namespace {

// Tabs closed in one go, and tabs kept after them (fewer, to keep the test
// quick).
constexpr int kBulk = 500;
constexpr int kKept = 100;

// Commands a tab may cost the session: its share of a rebuild (window, index,
// navigation, storage, Space data, ...) and of its close. Before #670 closing
// kBulk tabs in front of kKept others scheduled 3 commands for every tab
// left after each close, about 3 * kBulk * (kKept + kBulk / 2) (half a
// million); syncing only the tabs after each closed one would still be
// 3 * kBulk * kKept.
constexpr size_t kCommandsPerTab = 25;

class KoanSessionBulkCloseBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    SessionStartupPref::SetStartupPref(
        browser()->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  }

 protected:
  // The commands scheduled since the session was last written.
  size_t PendingCommands() {
    return SessionServiceTestHelper(browser()->GetProfile())
        .command_storage_manager()
        ->pending_commands()
        .size();
  }

  // Adds `count` tabs to the end of `space`. They never navigate, so they
  // cost no renderer, but the session tracks them as any tab.
  void AddTabsToSpace(const tab_groups::TabGroupId& space, int count) {
    TabStripModel* model = browser()->GetTabStripModel();
    for (int i = 0; i < count; ++i) {
      const int end = TabsOfSpace(model, space).back() + 1;
      model->AddWebContents(
          content::WebContents::Create(
              content::WebContents::CreateParams(browser()->GetProfile())),
          end, ui::PAGE_TRANSITION_TYPED, AddTabTypes::ADD_NONE, space);
    }
  }

  void Clear() {
    BrowserView* browser_view =
        BrowserView::GetBrowserViewForBrowser(browser());
    ASSERT_TRUE(browser_view);
    KoanBrowserViewController::From(browser_view)
        ->shortcuts()
        ->CloseUnpinnedTabs();
  }
};

}  // namespace

// Closing kBulk tabs one at a time, back to front as Clear does, in front of
// kKept other tabs: the session gets a few commands per tab, not a sync of
// every tab left after each close.
IN_PROC_BROWSER_TEST_F(KoanSessionBulkCloseBrowserTest,
                       ClosingTabsOneByOneWritesLinearCommands) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  KoanWorkspaceController* spaces = GetSpaces(browser());
  const tab_groups::TabGroupId space = spaces->GetSpaces()[0].id;
  AddTabsToSpace(space, kBulk + kKept);
  TabStripModel* model = browser()->GetTabStripModel();
  const int before = model->count();
  ASSERT_GE(before, kBulk + kKept);
  base::RunLoop().RunUntilIdle();
  FlushSession(browser());

  // In one task, as Clear's loop: nothing is written in between.
  const int last = model->count() - kKept - 1;
  ASSERT_GE(last - kBulk, 0);
  for (int index = last; index > last - kBulk; --index) {
    model->CloseWebContentsAt(index,
                              TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB |
                                  TabCloseTypes::CLOSE_USER_GESTURE);
  }
  EXPECT_EQ(before - kBulk, model->count());
  EXPECT_LE(PendingCommands(), kCommandsPerTab * before);

  // The tabs left are synced once, afterwards.
  base::RunLoop().RunUntilIdle();
  EXPECT_LE(PendingCommands(), kCommandsPerTab * before);
}

// Clear of a Space with kBulk tabs, in front of a Space with kKept more.
IN_PROC_BROWSER_TEST_F(KoanSessionBulkCloseBrowserTest,
                       ClearBeforeAnotherSpaceWritesLinearCommands) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  KoanWorkspaceController* spaces = GetSpaces(browser());
  spaces->CreateSpace(u"Work", u"", {});
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  const tab_groups::TabGroupId first = spaces->GetSpaces()[0].id;
  const tab_groups::TabGroupId work = spaces->GetSpaces()[1].id;
  AddTabsToSpace(work, kKept);
  spaces->SwitchTo(first);
  AddTabsToSpace(first, kBulk);
  TabStripModel* model = browser()->GetTabStripModel();
  const int before = model->count();
  const size_t work_tabs = TabsOfSpace(model, work).size();
  ASSERT_GE(work_tabs, static_cast<size_t>(kKept));
  base::RunLoop().RunUntilIdle();
  FlushSession(browser());

  ASSERT_NO_FATAL_FAILURE(Clear());
  // The first Space keeps its selected tab (and its empty tab, if any).
  EXPECT_LE(model->count(), before - kBulk + 1);
  EXPECT_EQ(work_tabs, TabsOfSpace(model, work).size());
  EXPECT_LE(PendingCommands(), kCommandsPerTab * before);
  base::RunLoop().RunUntilIdle();
  EXPECT_LE(PendingCommands(), kCommandsPerTab * before);
}

// The tabs left keep their order through a restore when a tab is added
// before the closes' sync has run: it syncs them with the new one, so none
// is left with an index that ties with the new tab's.
IN_PROC_BROWSER_TEST_F(KoanSessionBulkCloseBrowserTest,
                       PRE_OrderSurvivesClosesThenAnAdd) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  TabStripModel* model = browser()->GetTabStripModel();
  for (int i = 1; i <= 6; ++i) {
    chrome::AddTabAt(browser(),
                     GURL("chrome://version/?" + base::NumberToString(i)), -1,
                     /*foreground=*/false);
  }
  for (int i = 0; i < model->count(); ++i) {
    ASSERT_TRUE(content::WaitForLoadStop(model->GetWebContentsAt(i)));
  }
  base::RunLoop().RunUntilIdle();
  FlushSession(browser());

  // In one task: two closes, then a tab at the end.
  const auto index_of = [&](int n) {
    const GURL url("chrome://version/?" + base::NumberToString(n));
    for (int i = 0; i < model->count(); ++i) {
      if (model->GetWebContentsAt(i)->GetVisibleURL() == url) {
        return i;
      }
    }
    return -1;
  };
  model->CloseWebContentsAt(index_of(3), TabCloseTypes::CLOSE_USER_GESTURE);
  model->CloseWebContentsAt(index_of(2), TabCloseTypes::CLOSE_USER_GESTURE);
  chrome::AddTabAt(browser(), GURL("chrome://version/?7"), -1,
                   /*foreground=*/false);
  ASSERT_TRUE(
      content::WaitForLoadStop(model->GetWebContentsAt(model->count() - 1)));
  base::RunLoop().RunUntilIdle();
  FlushSession(browser());
}

IN_PROC_BROWSER_TEST_F(KoanSessionBulkCloseBrowserTest,
                       OrderSurvivesClosesThenAnAdd) {
  TabStripModel* model = browser()->GetTabStripModel();
  const auto pages = [&] {
    std::vector<std::string> queries;
    for (int i = 0; i < model->count(); ++i) {
      const GURL& url = model->GetWebContentsAt(i)->GetVisibleURL();
      if (url.host() == "version" && url.has_query()) {
        queries.emplace_back(url.query());
      }
    }
    return queries;
  };
  ASSERT_TRUE(base::test::RunUntil([&] { return pages().size() == 5; }))
      << testing::PrintToString(pages());
  EXPECT_THAT(pages(), testing::ElementsAre("1", "4", "5", "6", "7"));
}

}  // namespace koan
