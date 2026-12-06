// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// The agent indicator's pill while the user goes from one agent tab to
// another (#693): an agent connected as the `koan` CLI is, with two tabs of
// its own in one agent Space (`koan open --task "Work job"`, twice). Showing
// one of them and then the other changes the pill from one tab's to the
// other's, and announces it. Off the Mac that used to put a new contents view
// in the pill's widget, which deleted the widget's announcement view while
// its root view still pointed to it: the next announcement crashed the
// browser.

#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/test/run_until.h"
#include "base/values.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "koan/browser/agent/koan_agent_forwarder.h"
#include "koan/browser/agent/koan_agent_service.h"
#include "koan/browser/agent/koan_agent_session.h"
#include "koan/browser/ui/views/koan_agent_indicator.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "url/gurl.h"

namespace koan {

namespace {

using agent::AgentControlService;
using agent::AgentMessage;

constexpr uint64_t kConnection = 1;
constexpr char kClient[] = "0123456789abcdef0123456789abcdef";
constexpr char kTask[] = "Work job";

}  // namespace

class KoanAgentIndicatorBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
    ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
    service_ = AgentControlService::GetOrCreate();
    ASSERT_TRUE(service_);
    service_->ConnectClientForTesting({.connection_id = kConnection,
                                       .client_id = kClient,
                                       .label = "Test agent"});
  }

  void TearDownOnMainThread() override {
    // The agent ends its task: its tabs and its Space go.
    Send("Koan.endTask", base::DictValue().Set("task", kTask));
    service_ = nullptr;
    InProcessBrowserTest::TearDownOnMainThread();
  }

 protected:
  void Send(std::string method, base::DictValue params) {
    AgentMessage message;
    message.id = next_id_++;
    message.method = std::move(method);
    message.params = std::move(params);
    message.client_id = kClient;
    service_->SendMessageForTesting(kConnection, std::move(message));
  }

  // The agent's tabs in this window.
  std::vector<content::WebContents*> AgentTabs() {
    std::vector<content::WebContents*> tabs;
    for (const agent::ControlledTab& tab : service_->controlled_tabs()) {
      if (tab.agent_owned && tab.contents &&
          strip()->GetIndexOfWebContents(tab.contents) !=
              TabStripModel::kNoTab) {
        tabs.push_back(tab.contents);
      }
    }
    return tabs;
  }

  // Shows `contents` as a click on its row in the sidebar does.
  void Show(content::WebContents* contents) {
    const int index = strip()->GetIndexOfWebContents(contents);
    ASSERT_NE(index, TabStripModel::kNoTab);
    strip()->ActivateTabAt(index);
    ASSERT_EQ(contents, strip()->GetActiveWebContents());
  }

  KoanAgentIndicator* indicator() {
    KoanBrowserViewController* controller = KoanBrowserViewController::From(
        BrowserView::GetBrowserViewForBrowser(browser()));
    return controller ? controller->agent_indicator() : nullptr;
  }

  TabStripModel* strip() { return browser()->tab_strip_model(); }

  raw_ptr<AgentControlService> service_ = nullptr;
  int next_id_ = 1;
};

// `koan open --task "Work job"` twice: two background tabs in one agent
// Space. Showing one, then the other, and back, with the user's tab between:
// the pill follows the shown agent tab, and the browser lives.
IN_PROC_BROWSER_TEST_F(KoanAgentIndicatorBrowserTest,
                       SwitchingBetweenTwoAgentTabsInOneSpace) {
  content::WebContents* user = strip()->GetActiveWebContents();
  for (const char* page : {"/title1.html", "/title2.html"}) {
    Send("Koan.openTab",
         base::DictValue()
             .Set("url", embedded_test_server()->GetURL(page).spec())
             .Set("task", kTask));
  }
  ASSERT_TRUE(base::test::RunUntil([&] { return AgentTabs().size() == 2; }));
  const std::vector<content::WebContents*> tabs = AgentTabs();
  // In the background, both in the one agent Space of the task.
  EXPECT_EQ(user, strip()->GetActiveWebContents());
  tabs::TabInterface* first = tabs::TabInterface::GetFromContents(tabs[0]);
  tabs::TabInterface* second = tabs::TabInterface::GetFromContents(tabs[1]);
  ASSERT_TRUE(first->GetGroup());
  EXPECT_EQ(first->GetGroup(), second->GetGroup());
  EXPECT_TRUE(IsAgentSpace(*first->GetGroup()));

  ASSERT_TRUE(indicator());
  EXPECT_FALSE(indicator()->IsShowingForTesting());
  // The first agent tab: the pill, announced.
  Show(tabs[0]);
  EXPECT_TRUE(indicator()->IsShowingForTesting());
  // The other one (where the browser crashed), and back and forth: the
  // pill changes and is announced each time.
  for (int i = 1; i <= 4; ++i) {
    Show(tabs[i % 2]);
    EXPECT_TRUE(indicator()->IsShowingForTesting()) << i;
  }
  // The user's tab: no pill; an agent tab again: a new pill.
  Show(user);
  EXPECT_FALSE(indicator()->IsShowingForTesting());
  Show(tabs[1]);
  EXPECT_TRUE(indicator()->IsShowingForTesting());
  Show(tabs[0]);
  EXPECT_TRUE(indicator()->IsShowingForTesting());
}

}  // namespace koan
