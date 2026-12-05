// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// Switch to Tab stays in the profile of the Space being typed in (#743): the
// URL bar's open-tab rows, its kSwitchToTab and Navigate()'s lookup only
// land on a tab of the active Space's profile, never on an agent's tab;
// chrome:// pages (Settings' singleton tab) keep upstream's behaviour.

#include <optional>
#include <set>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/test/run_until.h"
#include "chrome/browser/autocomplete/chrome_autocomplete_provider_client.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/omnibox/browser/tab_matcher.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/tab_groups/tab_group_id.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_space_containers.h"
#include "koan/browser/ui/views/koan_url_bar.h"
#include "koan/browser/ui/views/koan_url_bar_controller.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace koan {

namespace {

class KoanSwitchToTabBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(embedded_test_server()->Start());
    shared_url_ =
        embedded_test_server()->GetURL("shared.example", "/title1.html");
    other_url_ =
        embedded_test_server()->GetURL("other.example", "/title2.html");
    work_only_url_ =
        embedded_test_server()->GetURL("work-only.example", "/title3.html");
  }

 protected:
  Profile* profile() { return browser()->GetProfile(); }
  TabStripModel* tab_strip() { return browser()->GetTabStripModel(); }
  content::WebContents* active() { return tab_strip()->GetActiveWebContents(); }

  KoanUrlBarController* url_bar() {
    return KoanBrowserViewController::From(
               BrowserView::GetBrowserViewForBrowser(browser()))
        ->url_bar();
  }

  // Opens `url` in a new foreground tab of the active Space, as the URL bar
  // does: the tab takes the Space's profile.
  content::WebContents* Open(const GURL& url) {
    NavigateParams params(browser(), url, ui::PAGE_TRANSITION_TYPED);
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
    ui_test_utils::NavigateToURL(&params);
    return params.navigated_or_inserted_contents;
  }

  // What the URL bar does with an open tab's row for `url` (its Switch to
  // Tab), as ChromeOmniboxClient::OnAutocompleteAccept() does: the
  // disposition it picks.
  WindowOpenDisposition RowDisposition(const GURL& url) {
    WindowOpenDisposition disposition = WindowOpenDisposition::kCurrentTab;
    MaybeAdjustOmniboxDisposition(browser(), /*is_open_tab_match=*/true, url,
                                  &disposition);
    return disposition;
  }

  // Navigate() as the URL bar calls it with `disposition`.
  void NavigateTo(const GURL& url, WindowOpenDisposition disposition) {
    NavigateParams params(browser(), url, ui::PAGE_TRANSITION_TYPED);
    params.disposition = disposition;
    Navigate(&params);
  }

  // The URLs of the open tabs the URL bar offers (its open-tab rows, the
  // tabs search; TabMatcherDesktop).
  std::set<GURL> OfferedTabs() {
    ChromeAutocompleteProviderClient client(profile());
    std::set<GURL> urls;
    for (const TabMatcher::TabWrapper& tab : client.GetTabMatcher().GetOpenTabs(
             /*input=*/nullptr, /*exclude_active_tab=*/false)) {
      urls.insert(tab.url);
    }
    return urls;
  }

  // The first Space (Default, no container) with shared.example and then
  // other.example open, and a Space with the Work profile with the same two,
  // and work-only.example. Leaves the Work Space active.
  void SetUpTwoProfiles() {
    spaces_ = GetSpaces(browser());
    ASSERT_TRUE(spaces_);
    ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
    default_space_ = spaces_->GetSpaces()[0].id;
    {
      ScopedListPrefUpdate update(profile()->GetPrefs(),
                                  prefs::kUserContainers);
      std::optional<containers::UserContainer> container =
          containers::AddUserContainer(update.Get(), u"Work");
      ASSERT_TRUE(container);
      work_ = container->id;
    }
    default_shared_ = Open(shared_url_);
    ASSERT_TRUE(default_shared_);
    default_other_ = Open(other_url_);
    ASSERT_TRUE(default_other_);

    spaces_->CreateSpace(u"Work", u"", {}, containers::Serialize(work_));
    ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
    work_space_ = *spaces_->GetActiveSpace();
    work_shared_ = Open(shared_url_);
    ASSERT_TRUE(work_shared_);
    work_only_ = Open(work_only_url_);
    ASSERT_TRUE(work_only_);
    work_other_ = Open(other_url_);
    ASSERT_TRUE(work_other_);

    ASSERT_EQ(std::nullopt, containers::ContainerOf(default_shared_));
    ASSERT_EQ(work_, containers::ContainerOf(work_shared_));
    ASSERT_EQ(work_, containers::ContainerOf(work_only_));
  }

  // Shows `space` with `tab` (one of its tabs) active.
  void ShowInSpace(const tab_groups::TabGroupId& space,
                   content::WebContents* tab) {
    spaces_->SwitchTo(space);
    ASSERT_EQ(space, spaces_->GetActiveSpace());
    tab_strip()->ActivateTabAt(tab_strip()->GetIndexOfWebContents(tab));
    ASSERT_EQ(tab, active());
  }

  raw_ptr<KoanWorkspaceController> spaces_ = nullptr;
  tab_groups::TabGroupId default_space_ = tab_groups::TabGroupId::CreateEmpty();
  tab_groups::TabGroupId work_space_ = tab_groups::TabGroupId::CreateEmpty();
  containers::ContainerId work_;
  GURL shared_url_;
  GURL other_url_;
  GURL work_only_url_;
  raw_ptr<content::WebContents> default_shared_ = nullptr;
  raw_ptr<content::WebContents> default_other_ = nullptr;
  raw_ptr<content::WebContents> work_shared_ = nullptr;
  raw_ptr<content::WebContents> work_only_ = nullptr;
  raw_ptr<content::WebContents> work_other_ = nullptr;
};

}  // namespace

// The issue's steps: the same page open in two Spaces with different
// profiles. Switch to Tab in each Space lands on that Space's own tab, though
// upstream's lookup (from the active tab on, in tab strip order) meets the
// other profile's first.
IN_PROC_BROWSER_TEST_F(KoanSwitchToTabBrowserTest,
                       EachSpaceSwitchesToItsOwnTab) {
  ASSERT_NO_FATAL_FAILURE(SetUpTwoProfiles());
  const int count = tab_strip()->count();

  ASSERT_NO_FATAL_FAILURE(ShowInSpace(work_space_, work_other_));
  EXPECT_EQ(WindowOpenDisposition::kSwitchToTab, RowDisposition(shared_url_));
  NavigateTo(shared_url_, WindowOpenDisposition::kSwitchToTab);
  EXPECT_EQ(work_shared_, active());
  EXPECT_EQ(work_space_, spaces_->GetActiveSpace());

  ASSERT_NO_FATAL_FAILURE(ShowInSpace(default_space_, default_other_));
  EXPECT_EQ(WindowOpenDisposition::kSwitchToTab, RowDisposition(shared_url_));
  NavigateTo(shared_url_, WindowOpenDisposition::kSwitchToTab);
  EXPECT_EQ(default_shared_, active());
  EXPECT_EQ(default_space_, spaces_->GetActiveSpace());

  // A singleton tab of a web page too.
  ASSERT_NO_FATAL_FAILURE(ShowInSpace(work_space_, work_other_));
  NavigateTo(shared_url_, WindowOpenDisposition::kSingletonTab);
  EXPECT_EQ(work_shared_, active());

  EXPECT_EQ(count, tab_strip()->count());
}

// The URL bar offers a Space's own profile's tabs only, whether or not Keep
// history apart for each profile is on (TabMatcherDesktop).
IN_PROC_BROWSER_TEST_F(KoanSwitchToTabBrowserTest,
                       OffersOnlyTheSpacesProfilesTabs) {
  ASSERT_NO_FATAL_FAILURE(SetUpTwoProfiles());
  for (const bool separate_history : {true, false}) {
    SCOPED_TRACE(separate_history);
    profile()->GetPrefs()->SetBoolean(prefs::kSpacesSeparateHistory,
                                      separate_history);
    ASSERT_NO_FATAL_FAILURE(ShowInSpace(work_space_, work_other_));
    EXPECT_TRUE(OfferedTabs().contains(work_only_url_));
    EXPECT_TRUE(OfferedTabs().contains(shared_url_));
    EXPECT_TRUE(IsOutsideSpaceProfile(browser(), default_shared_));
    EXPECT_FALSE(IsOutsideSpaceProfile(browser(), work_shared_));

    ASSERT_NO_FATAL_FAILURE(ShowInSpace(default_space_, default_other_));
    EXPECT_FALSE(OfferedTabs().contains(work_only_url_));
    EXPECT_TRUE(OfferedTabs().contains(shared_url_));
    EXPECT_FALSE(IsOutsideSpaceProfile(browser(), default_shared_));
    EXPECT_TRUE(IsOutsideSpaceProfile(browser(), work_shared_));
  }
}

// A page open only in the other profile: an open tab's row for it (one the
// list showed before the Space changed) doesn't switch Spaces and profiles;
// from a new-tab session (Ctrl+T) it opens a new tab in this Space's profile.
IN_PROC_BROWSER_TEST_F(KoanSwitchToTabBrowserTest,
                       OpenOnlyInTheOtherProfileOpensHere) {
  ASSERT_NO_FATAL_FAILURE(SetUpTwoProfiles());
  ASSERT_NO_FATAL_FAILURE(ShowInSpace(default_space_, default_other_));
  const int count = tab_strip()->count();

  EXPECT_EQ(WindowOpenDisposition::kCurrentTab, RowDisposition(work_only_url_));

  ASSERT_TRUE(url_bar()->OpenForNewTab());
  const WindowOpenDisposition disposition = RowDisposition(work_only_url_);
  EXPECT_EQ(WindowOpenDisposition::kNewForegroundTab, disposition);
  NavigateParams params(browser(), work_only_url_, ui::PAGE_TRANSITION_TYPED);
  params.disposition = disposition;
  ui_test_utils::NavigateToURL(&params);
  content::WebContents* opened = params.navigated_or_inserted_contents;
  ASSERT_TRUE(opened);
  EXPECT_NE(work_only_, opened);
  EXPECT_EQ(opened, active());
  EXPECT_EQ(count + 1, tab_strip()->count());
  EXPECT_EQ(default_space_, spaces_->GetActiveSpace());
  EXPECT_EQ(std::nullopt, containers::ContainerOf(opened));

  // Navigate()'s own lookup doesn't take Work's tab either: upstream then
  // opens the page as a singleton tab, a new one here, in this Space's
  // profile.
  tab_strip()->CloseWebContentsAt(tab_strip()->GetIndexOfWebContents(opened),
                                  TabCloseTypes::CLOSE_NONE);
  ASSERT_EQ(count, tab_strip()->count());
  ASSERT_NO_FATAL_FAILURE(ShowInSpace(default_space_, default_other_));
  NavigateTo(work_only_url_, WindowOpenDisposition::kSwitchToTab);
  EXPECT_NE(work_only_, active());
  EXPECT_NE(default_other_, active());
  EXPECT_EQ(default_space_, spaces_->GetActiveSpace());
  EXPECT_EQ(count + 1, tab_strip()->count());
  EXPECT_EQ(std::nullopt, containers::ContainerOf(active()));
}

// The other kSingletonTab callers: a chrome:// page is in no profile, so
// Settings' tab is found from any Space, as upstream does.
IN_PROC_BROWSER_TEST_F(KoanSwitchToTabBrowserTest,
                       SettingsSingletonTabFromAnySpace) {
  ASSERT_NO_FATAL_FAILURE(SetUpTwoProfiles());
  ASSERT_NO_FATAL_FAILURE(ShowInSpace(default_space_, default_other_));
  const GURL settings(chrome::kChromeUISettingsURL);
  NavigateParams params(browser(), settings, ui::PAGE_TRANSITION_AUTO_BOOKMARK);
  params.disposition = WindowOpenDisposition::kSingletonTab;
  ui_test_utils::NavigateToURL(&params);
  content::WebContents* settings_tab = params.navigated_or_inserted_contents;
  ASSERT_TRUE(settings_tab);
  ASSERT_EQ(settings_tab, active());
  const int count = tab_strip()->count();

  ASSERT_NO_FATAL_FAILURE(ShowInSpace(work_space_, work_other_));
  EXPECT_FALSE(IsOutsideSpaceProfile(browser(), settings_tab));
  NavigateTo(settings, WindowOpenDisposition::kSingletonTab);
  EXPECT_EQ(settings_tab, active());
  EXPECT_EQ(count, tab_strip()->count());
}

// Never an agent's tab: a user's tab an agent leases is left out too.
IN_PROC_BROWSER_TEST_F(KoanSwitchToTabBrowserTest, NeverAnAgentsTab) {
  ASSERT_NO_FATAL_FAILURE(SetUpTwoProfiles());
  ASSERT_NO_FATAL_FAILURE(ShowInSpace(default_space_, default_other_));
  containers::SetAgentLeased(default_shared_, true);
  EXPECT_TRUE(IsOutsideSpaceProfile(browser(), default_shared_));
  EXPECT_TRUE(IsOutsideSpaceProfile(nullptr, default_shared_));
  EXPECT_FALSE(OfferedTabs().contains(shared_url_));
  EXPECT_EQ(WindowOpenDisposition::kCurrentTab, RowDisposition(shared_url_));
  NavigateTo(shared_url_, WindowOpenDisposition::kSwitchToTab);
  EXPECT_NE(default_shared_, active());
  EXPECT_NE(work_shared_, active());

  containers::SetAgentLeased(default_shared_, false);
  EXPECT_FALSE(IsOutsideSpaceProfile(browser(), default_shared_));
}

}  // namespace koan
