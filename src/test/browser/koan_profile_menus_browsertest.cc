// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// The bookmark manager, Bookmark All Tabs, Cmd+Shift+T and the Mac's menu bar
// follow the active Space's real profile (#803, #797, tracker #742,
// .agent/notes/upstream/real-profiles.md, step 5): with
// features::kKoanRealProfiles on, chrome://bookmarks in a Work tab lists
// Work's bookmarks, Bookmark All Tabs saves the Work tabs into Work's
// bookmarks, Cmd+Shift+T reopens Work's last closed tab first, and the menu
// bar's Bookmarks and History are told to show Work's. Off, everything stays
// the window's.

#include <optional>
#include <string>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/ui/bookmarks/bookmarks_service_feature.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/test/bookmark_test_helpers.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/sessions/core/tab_restore_types.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_active_profile.h"
#include "koan/browser/ui/views/koan_active_profile_controller.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_space_profiles.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/views/widget/any_widget_observer.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/dialog_delegate.h"
#include "url/gurl.h"

namespace koan {

namespace {

Profile* ProfileOf(content::WebContents* contents) {
  return contents ? Profile::FromBrowserContext(contents->GetBrowserContext())
                  : nullptr;
}

bookmarks::BookmarkModel* Bookmarks(Profile* profile) {
  return BookmarkModelFactory::GetForBrowserContext(profile);
}

// The titles of the bookmarks the bookmark manager in `contents` lists that
// end in " bookmark" (from its own store's source, the BookmarksService the
// page is bound to), sorted, joined with ",".
std::string ManagerTitles(content::WebContents* contents) {
  const content::EvalJsResult result = content::EvalJs(contents, R"JS(
      (async () => {
        const {BookmarksApiProxyImpl} =
            await import('chrome://bookmarks/bookmarks.js');
        const nodes = await BookmarksApiProxyImpl.getInstance().getTree();
        return Object.values(nodes)
            .map(node => node.title)
            .filter(title => title.endsWith(' bookmark'))
            .sort()
            .join(',');
      })())JS");
  return result.is_string() ? result.ExtractString() : "(no list)";
}

// Accepts the next dialog shown (the Bookmark All Tabs editor) as its OK
// button would, after `show` shows it. False if none showed.
[[nodiscard]] bool AcceptNextDialog(base::OnceClosure show) {
  views::Widget* shown = nullptr;
  views::AnyWidgetObserver observer(views::test::AnyWidgetTestPasskey{});
  observer.set_shown_callback(
      base::BindLambdaForTesting([&](views::Widget* widget) {
        if (widget->widget_delegate() &&
            widget->widget_delegate()->AsDialogDelegate()) {
          shown = widget;
        }
      }));
  std::move(show).Run();
  if (!base::test::RunUntil([&] { return shown != nullptr; })) {
    return false;
  }
  shown->widget_delegate()->AsDialogDelegate()->AcceptDialog();
  return true;
}

// The first entry of `service` that is a closed tab of `url`, or null.
const sessions::tab_restore::Entry* ClosedTabOf(
    sessions::TabRestoreService* service,
    const GURL& url) {
  for (const auto& entry : service->entries()) {
    if (entry->type != sessions::tab_restore::Type::TAB) {
      continue;
    }
    const auto& tab = static_cast<const sessions::tab_restore::Tab&>(*entry);
    if (!tab.navigations.empty() &&
        tab.navigations[tab.normalized_navigation_index()].virtual_url() ==
            url) {
      return entry.get();
    }
  }
  return nullptr;
}

class KoanProfileMenusBrowserTest : public InProcessBrowserTest {
 public:
  KoanProfileMenusBrowserTest() {
    features_.InitAndEnableFeature(features::kKoanRealProfiles);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(embedded_test_server()->Start());
    ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
    spaces_ = GetSpaces(browser());
    ASSERT_TRUE(spaces_);
    default_space_ = spaces_->GetSpaces()[0].id;
    const std::optional<std::string> dir = CreateSpaceProfile(host(), u"Work");
    ASSERT_TRUE(dir);
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return real_profiles::GetLoadedProfile(*dir) != nullptr; }));
    work_ = real_profiles::GetLoadedProfile(*dir);
    spaces_->CreateSpace(u"Office", u"", {}, std::string(), *dir);
    ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
    office_ = *spaces_->GetActiveSpace();
    ASSERT_NE(office_, default_space_);
    ASSERT_TRUE(
        base::test::RunUntil([&] { return Active()->profile() == work(); }));
    for (Profile* profile : {host(), work()}) {
      bookmarks::test::WaitForBookmarkModelToLoad(Bookmarks(profile));
    }
  }

  void TearDownOnMainThread() override {
    spaces_ = nullptr;
    work_ = nullptr;
    InProcessBrowserTest::TearDownOnMainThread();
  }

 protected:
  Profile* host() { return browser()->GetProfile(); }
  Profile* work() { return work_; }
  TabStripModel* tabs() { return browser()->GetTabStripModel(); }
  KoanActiveProfileController* Active() {
    return KoanBrowserViewController::From(
               BrowserView::GetBrowserViewForBrowser(browser()))
        ->active_profile();
  }

  GURL PageOn(const std::string& page_host) {
    return embedded_test_server()->GetURL(page_host, "/title1.html");
  }

  // Opens `url` in a new foreground tab of the active Space, typed, once
  // Koan has put it in its Space (a posted task).
  content::WebContents* Open(const GURL& url) {
    NavigateParams params(browser(), url, ui::PAGE_TRANSITION_TYPED);
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
    ui_test_utils::NavigateToURL(&params);
    content::WebContents* contents = params.navigated_or_inserted_contents;
    if (!contents || !base::test::RunUntil([&] {
          tabs::TabInterface* tab =
              tabs::TabInterface::MaybeGetFromContents(contents);
          return tab && tab->GetGroup().has_value();
        })) {
      return nullptr;
    }
    return contents;
  }

  // Opens `url` in the active Space and closes it into Recently Closed.
  void OpenAndClose(const GURL& url) {
    content::WebContents* contents = Open(url);
    ASSERT_TRUE(contents);
    tabs()->CloseWebContentsAt(tabs()->GetIndexOfWebContents(contents),
                               TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  }

  // Switches Space and waits for the window to show its profile.
  void ShowSpace(const tab_groups::TabGroupId& space, Profile* profile) {
    spaces_->SwitchTo(space);
    ASSERT_TRUE(
        base::test::RunUntil([&] { return Active()->profile() == profile; }));
  }

  // The window's tab showing `url`, or null.
  content::WebContents* TabOf(const GURL& url) {
    for (int i = 0; i < tabs()->count(); ++i) {
      content::WebContents* contents = tabs()->GetWebContentsAt(i);
      if (contents->GetVisibleURL() == url) {
        return contents;
      }
    }
    return nullptr;
  }

  raw_ptr<KoanWorkspaceController> spaces_ = nullptr;
  tab_groups::TabGroupId default_space_ = tab_groups::TabGroupId::CreateEmpty();
  tab_groups::TabGroupId office_ = tab_groups::TabGroupId::CreateEmpty();

 private:
  base::test::ScopedFeatureList features_;
  raw_ptr<Profile> work_ = nullptr;
};

}  // namespace

// #803: the bookmark manager in a Work tab lists Work's bookmarks (it was
// bound to the window's, Default's), and in a Default tab Default's.
IN_PROC_BROWSER_TEST_F(KoanProfileMenusBrowserTest,
                       BookmarkManagerListsTheTabsProfiles) {
  Bookmarks(work())->AddURL(Bookmarks(work())->bookmark_bar_node(), 0,
                            u"Work bookmark", PageOn("work.example"));
  Bookmarks(host())->AddURL(Bookmarks(host())->bookmark_bar_node(), 0,
                            u"Personal bookmark", PageOn("home.example"));
  const GURL manager(chrome::kChromeUIBookmarksURL);

  content::WebContents* work_tab = Open(manager);
  ASSERT_TRUE(work_tab);
  ASSERT_EQ(work(), ProfileOf(work_tab));
  EXPECT_NE(BookmarksServiceFeature::From(browser()),
            BookmarksServiceFeatureFor(browser(), work_tab));
  EXPECT_EQ("Work bookmark", ManagerTitles(work_tab));
  // A bookmark made while it is open shows: it follows Work's model.
  Bookmarks(work())->AddURL(Bookmarks(work())->bookmark_bar_node(), 1,
                            u"Second bookmark", PageOn("second.example"));
  EXPECT_TRUE(base::test::RunUntil([&] {
    const content::EvalJsResult shown = content::EvalJs(work_tab, R"JS(
        (async () => {
          const {Store} = await import('chrome://bookmarks/bookmarks.js');
          return Object.values(Store.getInstance().data.nodes)
              .some(node => node.title === 'Second bookmark');
        })())JS");
    return shown.is_bool() && shown.ExtractBool();
  }));

  ShowSpace(default_space_, host());
  content::WebContents* home_tab = Open(manager);
  ASSERT_TRUE(home_tab);
  ASSERT_EQ(host(), ProfileOf(home_tab));
  EXPECT_EQ(BookmarksServiceFeature::From(browser()),
            BookmarksServiceFeatureFor(browser(), home_tab));
  EXPECT_EQ("Personal bookmark", ManagerTitles(home_tab));
}

// #797: Bookmark All Tabs in a Work Space saves Work's tabs (and only them)
// into Work's bookmarks.
IN_PROC_BROWSER_TEST_F(KoanProfileMenusBrowserTest,
                       BookmarkAllTabsSavesTheActiveProfilesTabs) {
  const GURL work_page = PageOn("work.example");
  const GURL work_page_2 = PageOn("work2.example");
  const GURL home_page = PageOn("home.example");
  ASSERT_EQ(work(), ProfileOf(Open(work_page)));
  ASSERT_EQ(work(), ProfileOf(Open(work_page_2)));
  ShowSpace(default_space_, host());
  ASSERT_EQ(host(), ProfileOf(Open(home_page)));
  ShowSpace(office_, work());

  EXPECT_EQ(work(), BookmarkAllTabsProfile(browser()));
  EXPECT_EQ(2, BookmarkAllTabsCount(browser()));
  EXPECT_TRUE(chrome::CanBookmarkAllTabs(browser()));
  EXPECT_TRUE(LeavesOutOfBookmarkAllTabs(browser(), TabOf(home_page)));
  EXPECT_FALSE(LeavesOutOfBookmarkAllTabs(browser(), TabOf(work_page)));
  ASSERT_TRUE(AcceptNextDialog(
      base::BindLambdaForTesting([&] { chrome::BookmarkAllTabs(browser()); })));

  EXPECT_TRUE(Bookmarks(work())->IsBookmarked(work_page));
  EXPECT_TRUE(Bookmarks(work())->IsBookmarked(work_page_2));
  EXPECT_FALSE(Bookmarks(work())->IsBookmarked(home_page));
  for (const GURL& page : {work_page, work_page_2, home_page}) {
    EXPECT_FALSE(Bookmarks(host())->IsBookmarked(page));
  }
}

// #797: Cmd+Shift+T reopens the active Space's profile's last closed tab
// first, in its profile, and then the most recent one when its profile has
// none left.
IN_PROC_BROWSER_TEST_F(KoanProfileMenusBrowserTest,
                       ReopenClosedTabIsTheSpacesProfilesFirst) {
  sessions::TabRestoreService* restore =
      TabRestoreServiceFactory::GetForProfile(host());
  ASSERT_TRUE(restore);
  restore->LoadTabsFromLastSession();
  ASSERT_TRUE(base::test::RunUntil([&] { return restore->IsLoaded(); }));

  const GURL work_page = PageOn("work.example");
  const GURL home_page = PageOn("home.example");
  OpenAndClose(work_page);
  ShowSpace(default_space_, host());
  OpenAndClose(home_page);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return ClosedTabOf(restore, work_page) && ClosedTabOf(restore, home_page);
  }));
  // Default's page is the most recent.
  ASSERT_EQ(ClosedTabOf(restore, home_page), restore->entries().front().get());

  ShowSpace(office_, work());
  ASSERT_TRUE(chrome::ExecuteCommand(browser(), IDC_RESTORE_TAB));
  ASSERT_TRUE(base::test::RunUntil([&] { return TabOf(work_page); }));
  EXPECT_EQ(work(), ProfileOf(TabOf(work_page)));
  EXPECT_FALSE(TabOf(home_page));
  EXPECT_FALSE(ClosedTabOf(restore, work_page));
  ASSERT_TRUE(ClosedTabOf(restore, home_page));

  // Nothing of Work's is left: the most recent, Default's, in its profile.
  ASSERT_TRUE(chrome::ExecuteCommand(browser(), IDC_RESTORE_TAB));
  ASSERT_TRUE(base::test::RunUntil([&] { return TabOf(home_page); }));
  EXPECT_EQ(host(), ProfileOf(TabOf(home_page)));
}

// #797, the Mac's menu bar: its Bookmarks and History follow the profile the
// last active window shows, and are told when it changes; a Koan profile's
// closed tabs are read from the host's list, filtered to its own.
IN_PROC_BROWSER_TEST_F(KoanProfileMenusBrowserTest,
                       MenuBarFollowsTheShownProfile) {
  int changes = 0;
  base::CallbackListSubscription subscription = AddShownProfileChangedCallback(
      base::BindLambdaForTesting([&] { ++changes; }));
  EXPECT_EQ(work(), MenuBarProfile(browser(), host()));
  EXPECT_EQ(host(), MenuBarProfile(nullptr, host()));
  EXPECT_EQ(work(), MenuBarProfile(browser(), work()));
  EXPECT_EQ(host(), ClosedTabsProfileOf(work()));
  EXPECT_EQ(host(), ClosedTabsProfileOf(host()));

  ShowSpace(default_space_, host());
  EXPECT_GE(changes, 1);
  EXPECT_EQ(host(), MenuBarProfile(browser(), host()));
  const int after_first = changes;
  ShowSpace(office_, work());
  EXPECT_GT(changes, after_first);
  EXPECT_EQ(work(), MenuBarProfile(browser(), host()));

  sessions::TabRestoreService* restore =
      TabRestoreServiceFactory::GetForProfile(host());
  restore->LoadTabsFromLastSession();
  ASSERT_TRUE(base::test::RunUntil([&] { return restore->IsLoaded(); }));
  const GURL work_page = PageOn("work.example");
  OpenAndClose(work_page);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return ClosedTabOf(restore, work_page); }));
  EXPECT_FALSE(HidesClosedEntryOf(work(), *ClosedTabOf(restore, work_page)));
  EXPECT_TRUE(HidesClosedEntryOf(host(), *ClosedTabOf(restore, work_page)));
}

class KoanProfileMenusFlagOffBrowserTest : public InProcessBrowserTest {
 public:
  KoanProfileMenusFlagOffBrowserTest() {
    features_.InitAndDisableFeature(features::kKoanRealProfiles);
  }

 private:
  base::test::ScopedFeatureList features_;
};

// Off, the bookmark manager is bound to the window's, Bookmark All Tabs
// saves every tab into the window's bookmarks, Cmd+Shift+T reopens the most
// recent tab and the menu bar shows the window's profile.
IN_PROC_BROWSER_TEST_F(KoanProfileMenusFlagOffBrowserTest,
                       EverythingStaysTheWindows) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  ASSERT_TRUE(embedded_test_server()->Start());
  Profile* profile = browser()->GetProfile();
  bookmarks::test::WaitForBookmarkModelToLoad(Bookmarks(profile));
  TabStripModel* tabs = browser()->GetTabStripModel();
  const auto open = [&](const GURL& url) {
    NavigateParams params(browser(), url, ui::PAGE_TRANSITION_TYPED);
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
    ui_test_utils::NavigateToURL(&params);
    return params.navigated_or_inserted_contents;
  };

  content::WebContents* manager = open(GURL(chrome::kChromeUIBookmarksURL));
  ASSERT_TRUE(manager);
  EXPECT_EQ(BookmarksServiceFeature::From(browser()),
            BookmarksServiceFeatureFor(browser(), manager));
  EXPECT_EQ(profile, MenuBarProfile(browser(), profile));
  EXPECT_EQ(profile, BookmarkAllTabsProfile(browser()));
  EXPECT_FALSE(LeavesOutOfBookmarkAllTabs(browser(), manager));

  const GURL page_1 = embedded_test_server()->GetURL("/title1.html");
  const GURL page_2 = embedded_test_server()->GetURL("/title2.html");
  ASSERT_TRUE(open(page_1));
  ASSERT_TRUE(open(page_2));
  ASSERT_TRUE(AcceptNextDialog(
      base::BindLambdaForTesting([&] { chrome::BookmarkAllTabs(browser()); })));
  EXPECT_TRUE(Bookmarks(profile)->IsBookmarked(page_1));
  EXPECT_TRUE(Bookmarks(profile)->IsBookmarked(page_2));

  sessions::TabRestoreService* restore =
      TabRestoreServiceFactory::GetForProfile(profile);
  restore->LoadTabsFromLastSession();
  ASSERT_TRUE(base::test::RunUntil([&] { return restore->IsLoaded(); }));
  for (const GURL& page : {page_1, page_2}) {
    for (int i = 0; i < tabs->count(); ++i) {
      if (tabs->GetWebContentsAt(i)->GetVisibleURL() == page) {
        tabs->CloseWebContentsAt(i, TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
        break;
      }
    }
  }
  ASSERT_TRUE(base::test::RunUntil([&] {
    return ClosedTabOf(restore, page_1) && ClosedTabOf(restore, page_2);
  }));
  EXPECT_FALSE(HidesClosedEntryOf(profile, *ClosedTabOf(restore, page_1)));
  ASSERT_TRUE(chrome::ExecuteCommand(browser(), IDC_RESTORE_TAB));
  // The most recent, page 2.
  EXPECT_TRUE(base::test::RunUntil([&] {
    for (int i = 0; i < tabs->count(); ++i) {
      if (tabs->GetWebContentsAt(i)->GetVisibleURL() == page_2) {
        return true;
      }
    }
    return false;
  }));
  EXPECT_TRUE(ClosedTabOf(restore, page_1));
}

}  // namespace koan
