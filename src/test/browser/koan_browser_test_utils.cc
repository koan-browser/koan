// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/test/browser/koan_browser_test_utils.h"

#include <utility>

#include "base/run_loop.h"
#include "base/test/run_until.h"
#include "chrome/browser/sessions/session_service_test_helper.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/tabs/public/tab_group.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_profile_move_question.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/views/controls/button/checkbox.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"
#include "ui/views/window/dialog_delegate.h"

namespace koan {

namespace {

KoanBrowserViewController* ControllerOf(BrowserWindowInterface* browser) {
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  return browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
}

// The first checkbox in `view`'s tree.
views::Checkbox* FindCheckbox(views::View* view) {
  if (auto* checkbox = views::AsViewClass<views::Checkbox>(view)) {
    return checkbox;
  }
  for (views::View* child : view->children()) {
    if (views::Checkbox* checkbox = FindCheckbox(child)) {
      return checkbox;
    }
  }
  return nullptr;
}

}  // namespace

bool AnswerProfileMoveQuestion(ProfileMoveAnswer answer) {
  if (!base::test::RunUntil(
          [] { return GetProfileMoveQuestion() != nullptr; })) {
    return false;
  }
  views::Widget* widget = GetProfileMoveQuestion();
  views::DialogDelegate* dialog = widget->widget_delegate()->AsDialogDelegate();
  if (!dialog) {
    return false;
  }
  if (answer == ProfileMoveAnswer::kMoveDontAsk) {
    views::Checkbox* checkbox = FindCheckbox(widget->GetRootView());
    if (!checkbox) {
      return false;
    }
    views::test::ButtonTestApi(checkbox).NotifyDefaultMouseClick();
    if (!checkbox->GetChecked()) {
      return false;
    }
  }
  if (answer == ProfileMoveAnswer::kCancel) {
    dialog->CancelDialog();
  } else {
    dialog->AcceptDialog();
  }
  return base::test::RunUntil(
      [] { return GetProfileMoveQuestion() == nullptr; });
}

bool ProfileMoveQuestionShows() {
  base::RunLoop().RunUntilIdle();
  return GetProfileMoveQuestion() != nullptr;
}

KoanWorkspaceController* GetSpaces(BrowserWindowInterface* browser) {
  KoanBrowserViewController* controller = ControllerOf(browser);
  return controller ? controller->workspaces() : nullptr;
}

KoanPinnedTabController* GetPinnedTabs(BrowserWindowInterface* browser) {
  KoanBrowserViewController* controller = ControllerOf(browser);
  return controller ? controller->pinned_tabs() : nullptr;
}

bool WaitForSpaceCount(BrowserWindowInterface* browser, size_t count) {
  return base::test::RunUntil([&] {
    KoanWorkspaceController* spaces = GetSpaces(browser);
    return spaces && spaces->GetSpaces().size() == count;
  });
}

std::vector<std::u16string> SpaceNames(BrowserWindowInterface* browser) {
  std::vector<std::u16string> names;
  if (KoanWorkspaceController* spaces = GetSpaces(browser)) {
    for (const KoanWorkspaceController::SpaceInfo& space :
         spaces->GetSpaces()) {
      names.push_back(space.name);
    }
  }
  return names;
}

void FlushSession(BrowserWindowInterface* browser) {
  SessionServiceTestHelper(browser->GetProfile()).SaveNow();
}

bool WaitForTabsToCommit(BrowserWindowInterface* browser) {
  return base::test::RunUntil([browser] {
    TabStripModel* model = browser->GetTabStripModel();
    for (int i = 0; i < model->count(); ++i) {
      const content::NavigationEntry* entry =
          model->GetWebContentsAt(i)->GetController().GetLastCommittedEntry();
      if (!entry || entry->IsInitialEntry()) {
        return false;
      }
    }
    return true;
  });
}

void QuitLikeAUser(BrowserWindowInterface* browser) {
  KoanWorkspaceController* spaces = GetSpaces(browser);
  if (spaces && !spaces->GetSpaces().empty()) {
    spaces->SwitchTo(spaces->GetSpaces().front().id);
  }
  EXPECT_TRUE(WaitForTabsToCommit(browser));
  base::RunLoop().RunUntilIdle();
  FlushSession(browser);
}

std::vector<int> TabsOfSpace(TabStripModel* tab_strip,
                             const tab_groups::TabGroupId& space) {
  std::vector<int> indices;
  const gfx::Range range =
      tab_strip->group_model()->GetTabGroup(space)->ListTabs();
  for (size_t i = range.start(); i < range.end(); ++i) {
    indices.push_back(static_cast<int>(i));
  }
  return indices;
}

HistoryDeletionWaiter::HistoryDeletionWaiter(history::HistoryService* history) {
  observation_.Observe(history);
}

HistoryDeletionWaiter::~HistoryDeletionWaiter() = default;

HistoryDeletionNotice HistoryDeletionWaiter::Wait() {
  return notice_.Take();
}

void HistoryDeletionWaiter::OnHistoryDeletions(
    history::HistoryService* history_service,
    const history::DeletionInfo& deletion_info) {
  if (notice_.IsReady()) {
    return;
  }
  HistoryDeletionNotice notice;
  notice.all_history = deletion_info.IsAllHistory();
  notice.has_time_range = deletion_info.time_range().IsValid();
  notice.restrict_urls = deletion_info.restrict_urls();
  if (!notice.all_history) {
    for (const history::URLRow& row : deletion_info.deleted_rows()) {
      notice.deleted_pages.insert(row.url());
    }
  }
  notice.deleted_visits = deletion_info.deleted_visit_ids();
  notice_.SetValue(std::move(notice));
}

}  // namespace koan
