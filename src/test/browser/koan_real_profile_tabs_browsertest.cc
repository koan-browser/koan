// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// A Space's tabs open in its real profile (#750, tracker #742,
// .agent/notes/upstream/real-profiles.md): with features::kKoanRealProfiles
// on, every way a tab is made for a Space makes it a WebContents of the
// Space's profile in the host's window, its logins stay apart from the
// host's, a link keeps its opener and referrer in it, and a discarded tab
// comes back in it (the audit's crash row 1, profiles-arc-audit.md). Off,
// every tab is the window's, as before.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/values.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/resource_coordinator/lifecycle_unit_state.mojom.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_external.h"
#include "chrome/browser/tab_list/tab_list_interface.h"
#include "chrome/browser/ui/bookmarks/bookmark_utils_desktop.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/singleton_tabs.h"
#include "chrome/browser/ui/startup/startup_browser_creator.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/test/bookmark_test_helpers.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/referrer.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_utils.h"
#include "extensions/common/extension.h"
#include "extensions/test/test_extension_dir.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_glance_controller.h"
#include "koan/browser/ui/views/koan_pinned_tabs.h"
#include "koan/browser/ui/views/koan_quick_window_controller.h"
#include "koan/browser/ui/views/koan_session_data.h"
#include "koan/browser/ui/views/koan_space_containers.h"
#include "koan/browser/ui/views/koan_space_profiles.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_tab_unload.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/cookies/canonical_cookie.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "services/network/public/mojom/cookie_manager.mojom.h"
#include "services/network/public/mojom/referrer_policy.mojom-shared.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace koan {

namespace {

Profile* ProfileOf(content::WebContents* contents) {
  return contents ? Profile::FromBrowserContext(contents->GetBrowserContext())
                  : nullptr;
}

KoanGlanceController* GlanceOf(BrowserWindowInterface* browser) {
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  return controller ? controller->glance() : nullptr;
}

// An extension page that can call chrome.tabs.
constexpr char kExtensionManifest[] = R"({
  "name": "Profile tabs",
  "version": "1",
  "manifest_version": 3,
  "permissions": ["tabs"]
})";

// The window sync item id of a synced tab (koan_window_sync_items.cc).
constexpr char kItemIdSessionKey[] = "koan.window_sync.item";

class KoanRealProfileTabsBrowserTest : public InProcessBrowserTest {
 public:
  KoanRealProfileTabsBrowserTest() {
    features_.InitAndEnableFeature(features::kKoanRealProfiles);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
    ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
    spaces_ = GetSpaces(browser());
    ASSERT_TRUE(spaces_);
    default_space_ = spaces_->GetSpaces()[0].id;
    // New Profile, then a Space with it (the Create-a-Space form).
    const std::optional<std::string> dir = CreateSpaceProfile(host(), u"Work");
    ASSERT_TRUE(dir);
    work_dir_ = *dir;
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return real_profiles::GetLoadedProfile(work_dir_) != nullptr; }));
    work_ = real_profiles::GetLoadedProfile(work_dir_);
    spaces_->CreateSpace(u"Office", u"", {}, std::string(), work_dir_);
    ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
    office_ = *spaces_->GetActiveSpace();
    ASSERT_NE(office_, default_space_);
  }

 protected:
  Profile* host() { return browser()->GetProfile(); }
  Profile* work() { return work_; }
  TabStripModel* tabs() { return browser()->GetTabStripModel(); }

  GURL Page(const std::string& path = "/title1.html") {
    return embedded_test_server()->GetURL(path);
  }

  // Opens `url` in a new tab: like the URL bar's new tab without a
  // `source`, like a link's Cmd-click from `source` with one.
  content::WebContents* OpenNewTab(
      const GURL& url,
      content::WebContents* source = nullptr,
      WindowOpenDisposition disposition =
          WindowOpenDisposition::kNewForegroundTab) {
    NavigateParams params(
        browser(), url,
        source ? ui::PAGE_TRANSITION_LINK : ui::PAGE_TRANSITION_TYPED);
    params.disposition = disposition;
    if (source) {
      params.source_contents = source;
      params.source_site_instance =
          source->GetPrimaryMainFrame()->GetSiteInstance();
      params.is_renderer_initiated = true;
      params.initiator_origin =
          source->GetPrimaryMainFrame()->GetLastCommittedOrigin();
      params.referrer =
          content::Referrer(source->GetLastCommittedURL(),
                            network::mojom::ReferrerPolicy::kAlways);
    }
    ui_test_utils::NavigateToURL(&params);
    return params.navigated_or_inserted_contents;
  }

  std::optional<tab_groups::TabGroupId> SpaceOf(
      content::WebContents* contents) {
    tabs::TabInterface* tab =
        contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
    return tab ? tab->GetGroup() : std::nullopt;
  }

  // The Space's empty tab, or null.
  content::WebContents* EmptyTabOf(const tab_groups::TabGroupId& space) {
    for (int index : TabsOfSpace(tabs(), space)) {
      if (IsEmptyTab(tabs()->GetTabAtIndex(index))) {
        return tabs()->GetWebContentsAt(index);
      }
    }
    return nullptr;
  }

  // The names of `profile`'s cookies.
  std::vector<std::string> CookieNames(Profile* profile) {
    base::test::TestFuture<const std::vector<net::CanonicalCookie>&> cookies;
    profile->GetDefaultStoragePartition()
        ->GetCookieManagerForBrowserProcess()
        ->GetAllCookies(cookies.GetCallback());
    std::vector<std::string> names;
    for (const net::CanonicalCookie& cookie : cookies.Get()) {
      names.push_back(cookie.Name());
    }
    return names;
  }

  // A Work tab with a login cookie, in the background (Default in front),
  // so it can be discarded.
  tabs::TabHandle BackgroundWorkTabWithLogin() {
    spaces_->SwitchTo(office_);
    content::WebContents* tab = OpenNewTab(Page());
    if (!tab || !content::ExecJs(
                    tab, "document.cookie = 'login=alice; max-age=3600';")) {
      return tabs::TabHandle();
    }
    spaces_->SwitchTo(default_space_);
    return tabs::TabInterface::GetFromContents(tab)->GetHandle();
  }

  // Shows the discarded tab again: it reloads, in its own profile, and still
  // has its profile's login.
  void ExpectReloadsInWork(tabs::TabHandle handle) {
    tabs::TabInterface* tab = handle.Get();
    ASSERT_TRUE(tab);
    content::WebContents* contents = tab->GetContents();
    EXPECT_TRUE(contents->WasDiscarded());
    EXPECT_EQ(work(), ProfileOf(contents));
    EXPECT_EQ(work(), Profile::FromBrowserContext(
                          contents->GetSiteInstance()->GetBrowserContext()));
    spaces_->SwitchTo(office_);
    tabs()->ActivateTabAt(tabs()->GetIndexOfTab(tab));
    contents = tab->GetContents();
    // As a discarded tab does when it is shown in a focused window
    // (TabLifecycleUnit::Load()).
    contents->GetController().SetNeedsReload();
    contents->GetController().LoadIfNecessary();
    ASSERT_TRUE(content::WaitForLoadStop(contents));
    EXPECT_EQ(Page(), contents->GetLastCommittedURL());
    EXPECT_EQ(work(), ProfileOf(contents));
    EXPECT_EQ("login=alice", content::EvalJs(contents, "document.cookie"));
  }

  // Loads the test extension into `profile` and returns its page's URL.
  GURL LoadExtensionInto(Profile* profile) {
    extension_dir_.WriteManifest(kExtensionManifest);
    extension_dir_.WriteFile(FILE_PATH_LITERAL("page.html"),
                             "<title>Extension page</title>");
    scoped_refptr<const extensions::Extension> extension =
        extensions::ChromeTestExtensionLoader(profile).LoadExtension(
            extension_dir_.UnpackedPath());
    return extension ? extension->GetResourceURL("page.html") : GURL();
  }

  raw_ptr<KoanWorkspaceController> spaces_ = nullptr;
  tab_groups::TabGroupId default_space_ = tab_groups::TabGroupId::CreateEmpty();
  tab_groups::TabGroupId office_ = tab_groups::TabGroupId::CreateEmpty();
  std::string work_dir_;

 private:
  base::test::ScopedFeatureList features_;
  raw_ptr<Profile> work_ = nullptr;
  extensions::TestExtensionDir extension_dir_;
};

}  // namespace

// Cmd+T, the URL bar's new tab and a Space's empty tab (its new tab page):
// in the Space's profile; the Default Space's in the host's.
IN_PROC_BROWSER_TEST_F(KoanRealProfileTabsBrowserTest,
                       NewTabsAreTheSpacesProfile) {
  // Upstream's new tab (Ctrl+T in a window without Koan's URL bar).
  chrome::AddTabAt(browser(), GURL(), -1, /*foreground=*/true);
  EXPECT_EQ(work(), ProfileOf(tabs()->GetActiveWebContents()));
  EXPECT_EQ(office_, SpaceOf(tabs()->GetActiveWebContents()));

  content::WebContents* in_office = OpenNewTab(Page());
  ASSERT_TRUE(in_office);
  EXPECT_EQ(work(), ProfileOf(in_office));
  EXPECT_EQ(office_, SpaceOf(in_office));
  EXPECT_TRUE(content::WaitForLoadStop(in_office));
  EXPECT_EQ(Page(), in_office->GetLastCommittedURL());

  spaces_->SwitchTo(default_space_);
  content::WebContents* in_default = OpenNewTab(Page());
  ASSERT_TRUE(in_default);
  EXPECT_EQ(host(), ProfileOf(in_default));
  EXPECT_EQ(default_space_, SpaceOf(in_default));

  // Set Profile on a Space without one: its new tabs open in the profile.
  spaces_->CreateSpace(u"Later", u"", {});
  ASSERT_TRUE(WaitForSpaceCount(browser(), 3));
  const tab_groups::TabGroupId later = *spaces_->GetActiveSpace();
  spaces_->SetSpaceProfile(later, work_dir_);
  EXPECT_EQ(work(), ProfileOf(OpenNewTab(Page())));
  // And back.
  spaces_->SetSpaceProfile(later, std::string());
  EXPECT_EQ(host(), ProfileOf(OpenNewTab(Page())));
}

// A Space's empty tab stays the window's (until #752 keeps a Space's tabs in
// their profile across a restart, it is what brings the Space back): a page
// loaded in it, a bookmark or a dropped link, opens in a new tab of the
// Space's profile instead, and the empty tab stays.
IN_PROC_BROWSER_TEST_F(KoanRealProfileTabsBrowserTest,
                       TheEmptyTabHoldsTheSpaceAndOpensInItsProfile) {
  content::WebContents* empty = EmptyTabOf(office_);
  ASSERT_TRUE(empty);
  EXPECT_EQ(host(), ProfileOf(empty));
  EXPECT_EQ(host(), ProfileOf(EmptyTabOf(default_space_)));

  NavigateParams in_empty(browser(), Page("/title2.html"),
                          ui::PAGE_TRANSITION_AUTO_BOOKMARK);
  in_empty.disposition = WindowOpenDisposition::kCurrentTab;
  in_empty.source_contents = empty;
  ui_test_utils::NavigateToURL(&in_empty);
  content::WebContents* opened = in_empty.navigated_or_inserted_contents;
  ASSERT_TRUE(opened);
  EXPECT_NE(empty, opened);
  EXPECT_EQ(work(), ProfileOf(opened));
  EXPECT_EQ(office_, SpaceOf(opened));
  EXPECT_EQ(Page("/title2.html"), opened->GetLastCommittedURL());
  EXPECT_EQ(empty, EmptyTabOf(office_));

  // In the Default Space, the empty tab is the Space's profile's: it loads
  // there, as before.
  content::WebContents* default_empty = EmptyTabOf(default_space_);
  spaces_->SwitchTo(default_space_);
  NavigateParams in_default(browser(), Page("/title3.html"),
                            ui::PAGE_TRANSITION_AUTO_BOOKMARK);
  in_default.disposition = WindowOpenDisposition::kCurrentTab;
  in_default.source_contents = default_empty;
  ui_test_utils::NavigateToURL(&in_default);
  EXPECT_EQ(default_empty, in_default.navigated_or_inserted_contents);

  // Set Profile on a Space: its empty tab stays the window's.
  spaces_->CreateSpace(u"Later", u"", {});
  ASSERT_TRUE(WaitForSpaceCount(browser(), 3));
  const tab_groups::TabGroupId later = *spaces_->GetActiveSpace();
  spaces_->SetSpaceProfile(later, work_dir_);
  content::RunAllTasksUntilIdle();
  EXPECT_EQ(host(), ProfileOf(EmptyTabOf(later)));
}

// The URL bar in a Space's tab navigates that tab (upstream dropped the
// source of a navigation from another profile than the window's, which
// turned it into a new tab), and Alt+Enter opens a new tab of the Space.
IN_PROC_BROWSER_TEST_F(KoanRealProfileTabsBrowserTest,
                       UrlBarNavigatesTheTabInPlace) {
  content::WebContents* tab = OpenNewTab(Page());
  ASSERT_TRUE(tab);
  ASSERT_TRUE(content::WaitForLoadStop(tab));
  const int count = tabs()->count();

  NavigateParams typed(
      browser(), Page("/title2.html"),
      ui::PageTransitionFromInt(ui::PAGE_TRANSITION_TYPED |
                                ui::PAGE_TRANSITION_FROM_ADDRESS_BAR));
  typed.disposition = WindowOpenDisposition::kCurrentTab;
  ui_test_utils::NavigateToURL(&typed);
  EXPECT_EQ(tab, typed.navigated_or_inserted_contents);
  EXPECT_EQ(count, tabs()->count());
  EXPECT_EQ(Page("/title2.html"), tab->GetLastCommittedURL());
  EXPECT_EQ(work(), ProfileOf(tab));
  EXPECT_TRUE(tab->GetController().CanGoBack());

  content::WebContents* alt_enter = OpenNewTab(
      Page("/title3.html"), nullptr, WindowOpenDisposition::kNewForegroundTab);
  ASSERT_TRUE(alt_enter);
  EXPECT_NE(tab, alt_enter);
  EXPECT_EQ(work(), ProfileOf(alt_enter));
  EXPECT_EQ(office_, SpaceOf(alt_enter));
}

// A link from a Space's page (Cmd-click, target=_blank, window.open() with
// and without noopener): the new tab is in the page's profile, and keeps the
// opener, the referrer and the tab strip's opener.
IN_PROC_BROWSER_TEST_F(KoanRealProfileTabsBrowserTest,
                       LinksKeepTheirProfileOpenerAndReferrer) {
  content::WebContents* page = OpenNewTab(Page());
  ASSERT_TRUE(page);
  ASSERT_TRUE(content::WaitForLoadStop(page));

  // Cmd-click / the context menu's "Open Link in New Tab".
  content::WebContents* clicked = OpenNewTab(Page("/title2.html"), page);
  ASSERT_TRUE(clicked);
  ASSERT_TRUE(content::WaitForLoadStop(clicked));
  EXPECT_EQ(work(), ProfileOf(clicked));
  EXPECT_EQ(office_, SpaceOf(clicked));
  EXPECT_EQ(Page().spec(), content::EvalJs(clicked, "document.referrer"));
  EXPECT_EQ(tabs::TabInterface::GetFromContents(page),
            tabs()->GetOpenerOfTabAt(tabs()->GetIndexOfWebContents(clicked)));

  // window.open() keeps window.opener.
  {
    ui_test_utils::TabAddedWaiter added(browser());
    ASSERT_TRUE(content::ExecJs(
        page, content::JsReplace("window.open($1)", Page("/title2.html"))));
    content::WebContents* opened = added.Wait();
    ASSERT_TRUE(opened);
    ASSERT_TRUE(content::WaitForLoadStop(opened));
    EXPECT_EQ(work(), ProfileOf(opened));
    EXPECT_EQ(true, content::EvalJs(opened, "window.opener !== null"));
    EXPECT_EQ(Page().spec(), content::EvalJs(opened, "document.referrer"));
    EXPECT_EQ(office_, SpaceOf(opened));
  }
  // noopener: no opener, still the page's profile.
  {
    ui_test_utils::TabAddedWaiter added(browser());
    ASSERT_TRUE(content::ExecJs(
        page, content::JsReplace("window.open($1, '_blank', 'noopener')",
                                 Page("/title3.html"))));
    content::WebContents* opened = added.Wait();
    ASSERT_TRUE(opened);
    ASSERT_TRUE(content::WaitForLoadStop(opened));
    EXPECT_EQ(work(), ProfileOf(opened));
    EXPECT_EQ(true, content::EvalJs(opened, "window.opener === null"));
  }
  // target=_blank.
  {
    ui_test_utils::TabAddedWaiter added(browser());
    ASSERT_TRUE(content::ExecJs(
        page, content::JsReplace("const a = document.createElement('a');"
                                 "a.href = $1; a.target = '_blank';"
                                 "a.rel = 'opener';"
                                 "document.body.appendChild(a); a.click();",
                                 Page("/title2.html"))));
    content::WebContents* opened = added.Wait();
    ASSERT_TRUE(opened);
    ASSERT_TRUE(content::WaitForLoadStop(opened));
    EXPECT_EQ(work(), ProfileOf(opened));
    EXPECT_EQ(true, content::EvalJs(opened, "window.opener !== null"));
  }
}

// Logins stay apart: a cookie set in a Work tab is Work's only.
IN_PROC_BROWSER_TEST_F(KoanRealProfileTabsBrowserTest, LoginsStayApart) {
  content::WebContents* in_work = OpenNewTab(Page());
  ASSERT_TRUE(in_work);
  ASSERT_TRUE(content::ExecJs(in_work,
                              "document.cookie = 'login=alice; max-age=3600';"
                              "localStorage.setItem('theme', 'dark');"));
  EXPECT_EQ("login=alice", content::EvalJs(in_work, "document.cookie"));
  EXPECT_EQ(std::vector<std::string>{"login"}, CookieNames(work()));
  EXPECT_TRUE(CookieNames(host()).empty());

  content::WebContents* also_work = OpenNewTab(Page("/title2.html"));
  EXPECT_EQ("login=alice", content::EvalJs(also_work, "document.cookie"));
  EXPECT_EQ("dark",
            content::EvalJs(also_work, "localStorage.getItem('theme')"));

  spaces_->SwitchTo(default_space_);
  content::WebContents* in_default = OpenNewTab(Page());
  ASSERT_TRUE(in_default);
  EXPECT_EQ(host(), ProfileOf(in_default));
  EXPECT_EQ("", content::EvalJs(in_default, "document.cookie"));
  EXPECT_EQ(true, content::EvalJs(in_default,
                                  "localStorage.getItem('theme') === null"));
  ASSERT_TRUE(content::ExecJs(in_default,
                              "document.cookie = 'login=bob; max-age=3600';"));
  EXPECT_EQ("login=alice", content::EvalJs(also_work, "document.cookie"));
  EXPECT_EQ("login=bob", content::EvalJs(in_default, "document.cookie"));
}

// Bookmarks, Essentials and New Split open in the Space's profile.
IN_PROC_BROWSER_TEST_F(KoanRealProfileTabsBrowserTest,
                       BookmarksEssentialsAndNewSplit) {
  bookmarks::BookmarkModel* bookmarks =
      BookmarkModelFactory::GetForBrowserContext(host());
  bookmarks::test::WaitForBookmarkModelToLoad(bookmarks);
  const bookmarks::BookmarkNode* bookmark = bookmarks->AddURL(
      bookmarks->bookmark_bar_node(), 0, u"Page", Page("/title2.html"));
  ui_test_utils::TabAddedWaiter added(browser());
  bookmarks::OpenAllIfAllowed(browser(), {bookmark},
                              WindowOpenDisposition::kNewForegroundTab);
  content::WebContents* from_bookmark = added.Wait();
  ASSERT_TRUE(from_bookmark);
  EXPECT_EQ(work(), ProfileOf(from_bookmark));
  EXPECT_EQ(office_, SpaceOf(from_bookmark));

  // An Essential made from a Work tab stays Work's; its links and a pinned
  // tab opened while the Space shows (chrome.tabs.create({pinned: true}))
  // are Work's.
  content::WebContents* page = OpenNewTab(Page());
  ASSERT_TRUE(page);
  ASSERT_TRUE(content::WaitForLoadStop(page));
  GetPinnedTabs(browser())->AddToEssentials(
      tabs::TabInterface::GetFromContents(page));
  ASSERT_TRUE(tabs::TabInterface::GetFromContents(page)->IsPinned());
  EXPECT_EQ(work(), ProfileOf(page));
  content::WebContents* from_essential = OpenNewTab(Page("/title2.html"), page);
  ASSERT_TRUE(from_essential);
  EXPECT_EQ(work(), ProfileOf(from_essential));
  NavigateParams pinned(browser(), Page("/title3.html"),
                        ui::PAGE_TRANSITION_LINK);
  pinned.disposition = WindowOpenDisposition::kNewBackgroundTab;
  pinned.tabstrip_add_types = AddTabTypes::ADD_PINNED;
  ui_test_utils::NavigateToURL(&pinned);
  ASSERT_TRUE(pinned.navigated_or_inserted_contents);
  EXPECT_EQ(work(), ProfileOf(pinned.navigated_or_inserted_contents));

  // New Split from a Work tab: its empty pane, then what the URL bar opens
  // there takes the pane's place, in Work.
  content::WebContents* left = OpenNewTab(Page("/title2.html"));
  ASSERT_TRUE(left);
  tabs::TabInterface* left_tab = tabs::TabInterface::GetFromContents(left);
  chrome::NewSplitTab(browser(), split_tabs::SplitTabLayout::kSideBySide,
                      split_tabs::SplitTabCreatedSource::kKeyboardShortcut);
  tabs::TabInterface* pane = tabs()->GetActiveTab();
  ASSERT_NE(left_tab, pane);
  ASSERT_TRUE(pane->IsSplit());
  EXPECT_TRUE(IsEmptyTab(pane));
  const tabs::TabHandle pane_handle = pane->GetHandle();
  ui_test_utils::SendToOmniboxAndSubmit(browser(), Page("/title3.html").spec());
  tabs::TabInterface* opened = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    opened = tabs()->GetActiveTab();
    return opened && opened != left_tab && opened->IsSplit() &&
           opened->GetSplit() == left_tab->GetSplit() &&
           opened->GetContents()->GetVisibleURL() == Page("/title3.html");
  }));
  EXPECT_EQ(work(), ProfileOf(opened->GetContents()));
  EXPECT_EQ(office_, opened->GetGroup());
  EXPECT_TRUE(base::test::RunUntil([&] { return !pane_handle.Get(); }));
}

// Space routing and links from other apps: the tab is made in the profile
// of the Space it goes to.
IN_PROC_BROWSER_TEST_F(KoanRealProfileTabsBrowserTest,
                       RoutedAndExternalLinksOpenInTheirSpacesProfile) {
  // From another app, with Office in front.
  {
    ui_test_utils::TabAddedWaiter added(browser());
    base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
    command_line.AppendArg(Page("/title2.html").spec());
    StartupBrowserCreator::ProcessCommandLineAlreadyRunning(
        command_line, base::FilePath(),
        {host()->GetPath(), StartupProfileMode::kBrowserWindow});
    content::WebContents* external = added.Wait();
    ASSERT_TRUE(external);
    EXPECT_EQ(work(), ProfileOf(external));
    EXPECT_EQ(office_, SpaceOf(external));
  }

  // A route to Office: from the Default Space, the URL bar's tab and a link
  // from another app go there, made in Work.
  {
    ScopedListPrefUpdate update(host()->GetPrefs(), prefs::kSpaceRoutes);
    base::DictValue route;
    route.Set("reference", "title3");
    route.Set("match_type", "contains");
    route.Set("space", "Office");
    update->Append(std::move(route));
  }
  spaces_->SwitchTo(default_space_);
  content::WebContents* routed = OpenNewTab(Page("/title3.html"));
  ASSERT_TRUE(routed);
  EXPECT_EQ(work(), ProfileOf(routed));
  EXPECT_TRUE(base::test::RunUntil([&] { return SpaceOf(routed) == office_; }));
  // Not routed: the Default Space's.
  spaces_->SwitchTo(default_space_);
  content::WebContents* plain = OpenNewTab(Page("/title2.html"));
  EXPECT_EQ(host(), ProfileOf(plain));
  EXPECT_EQ(default_space_, SpaceOf(plain));

  spaces_->SwitchTo(default_space_);
  ui_test_utils::TabAddedWaiter added(browser());
  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  command_line.AppendArg(Page("/title3.html").spec());
  StartupBrowserCreator::ProcessCommandLineAlreadyRunning(
      command_line, base::FilePath(),
      {host()->GetPath(), StartupProfileMode::kBrowserWindow});
  content::WebContents* external = added.Wait();
  ASSERT_TRUE(external);
  EXPECT_EQ(work(), ProfileOf(external));
  EXPECT_TRUE(
      base::test::RunUntil([&] { return SpaceOf(external) == office_; }));
}

// Glance from a Work tab is Work's, and so are the tab and the split it
// becomes.
IN_PROC_BROWSER_TEST_F(KoanRealProfileTabsBrowserTest,
                       GlanceExpandAndSplitStayInTheProfile) {
  content::WebContents* page = OpenNewTab(Page());
  ASSERT_TRUE(page);
  ASSERT_TRUE(content::WaitForLoadStop(page));
  KoanGlanceController* glance = GlanceOf(browser());
  ASSERT_TRUE(glance);
  const auto open_glance = [&](const GURL& url) -> content::WebContents* {
    glance->Open(
        content::OpenURLParams(
            url, content::Referrer(), WindowOpenDisposition::kNewForegroundTab,
            ui::PAGE_TRANSITION_LINK, /*is_renderer_initiated=*/false),
        tabs()->GetActiveWebContents());
    content::WebContents* contents = glance->contents();
    return contents && content::WaitForLoadStop(contents) ? contents : nullptr;
  };

  content::WebContents* peek = open_glance(Page("/title2.html"));
  ASSERT_TRUE(peek);
  EXPECT_EQ(work(), ProfileOf(peek));
  glance->ExpandToTab();
  ASSERT_EQ(peek, tabs()->GetActiveWebContents());
  EXPECT_EQ(work(), ProfileOf(peek));
  EXPECT_EQ(office_, SpaceOf(peek));

  content::WebContents* split = open_glance(Page("/title3.html"));
  ASSERT_TRUE(split);
  EXPECT_EQ(work(), ProfileOf(split));
  glance->OpenInSplit();
  const int index = tabs()->GetIndexOfWebContents(split);
  ASSERT_NE(TabStripModel::kNoTab, index);
  EXPECT_TRUE(tabs()->GetTabAtIndex(index)->IsSplit());
  EXPECT_EQ(work(), ProfileOf(split));

  // From the Default Space, the host's.
  spaces_->SwitchTo(default_space_);
  content::WebContents* host_page = OpenNewTab(Page());
  ASSERT_TRUE(content::WaitForLoadStop(host_page));
  content::WebContents* host_peek = open_glance(Page("/title2.html"));
  ASSERT_TRUE(host_peek);
  EXPECT_EQ(host(), ProfileOf(host_peek));
  glance->Close();
}

// The quick window is the host's popup; its page is the profile of the Space
// the link would have gone to.
IN_PROC_BROWSER_TEST_F(KoanRealProfileTabsBrowserTest,
                       QuickWindowPageIsTheSpacesProfile) {
  ui_test_utils::BrowserCreatedObserver created;
  ASSERT_TRUE(OpenQuickWindowFromUrlBar(browser(), Page("/title2.html"),
                                        ui::PAGE_TRANSITION_TYPED,
                                        std::string()));
  BrowserWindowInterface* quick = created.Wait();
  ASSERT_TRUE(quick);
  ASSERT_TRUE(IsQuickWindow(quick));
  EXPECT_EQ(host(), quick->GetProfile());
  content::WebContents* page =
      quick->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(page);
  ASSERT_TRUE(content::WaitForLoadStop(page));
  EXPECT_EQ(work(), ProfileOf(page));
  EXPECT_EQ(Page("/title2.html"), page->GetLastCommittedURL());
}

// chrome.tabs.create() from an extension of Work: its tab is Work's, in a
// Space of Work even when another Space is in front; the host's extension's
// tab goes to the host's Space.
IN_PROC_BROWSER_TEST_F(KoanRealProfileTabsBrowserTest,
                       ExtensionTabsOpenInTheExtensionsProfile) {
  const GURL work_page = LoadExtensionInto(work());
  ASSERT_TRUE(work_page.is_valid());
  // Its page opens in the Space of its profile, where it loads.
  content::WebContents* extension_tab = OpenNewTab(work_page);
  ASSERT_TRUE(extension_tab);
  ASSERT_TRUE(content::WaitForLoadStop(extension_tab));
  EXPECT_EQ(work(), ProfileOf(extension_tab));
  EXPECT_EQ(work_page, extension_tab->GetLastCommittedURL());
  EXPECT_EQ(u"Extension page", extension_tab->GetTitle());

  const auto create_from = [&](content::WebContents* caller,
                               const GURL& url) -> content::WebContents* {
    ui_test_utils::TabAddedWaiter added(browser());
    if (!content::ExecJs(
            caller, content::JsReplace("chrome.tabs.create({url: $1})", url))) {
      return nullptr;
    }
    return added.Wait();
  };

  content::WebContents* created = create_from(extension_tab, Page());
  ASSERT_TRUE(created);
  EXPECT_EQ(work(), ProfileOf(created));
  EXPECT_EQ(office_, SpaceOf(created));

  // With the Default Space in front: still Work's, in Office.
  spaces_->SwitchTo(default_space_);
  content::WebContents* while_default =
      create_from(extension_tab, Page("/title2.html"));
  ASSERT_TRUE(while_default);
  EXPECT_EQ(work(), ProfileOf(while_default));
  EXPECT_EQ(office_, SpaceOf(while_default));
}

// Every way a Work tab is discarded (Memory Saver, chrome.tabs.discard,
// Koan's Unload, Unload Space, a pinned tab's unload) makes its replacement
// in Work, and it reloads there with Work's login: the audit's crash row 1
// (TabModel::DiscardContents()'s CHECK, then content's on reload).
IN_PROC_BROWSER_TEST_F(KoanRealProfileTabsBrowserTest,
                       DiscardAndReloadStayInTheProfile) {
  // Memory Saver (proactive) and an urgent discard.
  for (auto reason : {::mojom::LifecycleUnitDiscardReason::PROACTIVE,
                      ::mojom::LifecycleUnitDiscardReason::URGENT}) {
    tabs::TabHandle handle = BackgroundWorkTabWithLogin();
    ASSERT_TRUE(handle.Get());
    auto* unit =
        resource_coordinator::TabLifecycleUnitExternal::FromWebContents(
            handle.Get()->GetContents());
    ASSERT_TRUE(unit);
    ASSERT_TRUE(unit->DiscardTab(reason));
    ExpectReloadsInWork(handle);
  }

  // chrome.tabs.discard(tabId) (TabsDiscardFunction).
  {
    tabs::TabHandle handle = BackgroundWorkTabWithLogin();
    ASSERT_TRUE(handle.Get());
    ASSERT_TRUE(TabListInterface::From(browser())->DiscardTab(handle));
    ExpectReloadsInWork(handle);
  }

  // Koan's Unload (the tab menu, the sidebar).
  {
    tabs::TabHandle handle = BackgroundWorkTabWithLogin();
    ASSERT_TRUE(handle.Get());
    UnloadTab(handle.Get()->GetContents());
    ASSERT_TRUE(handle.Get()->GetContents()->WasDiscarded());
    ExpectReloadsInWork(handle);
  }

  // Unload Space.
  {
    tabs::TabHandle handle = BackgroundWorkTabWithLogin();
    ASSERT_TRUE(handle.Get());
    spaces_->UnloadSpace(office_);
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return handle.Get()->GetContents()->WasDiscarded(); }));
    ExpectReloadsInWork(handle);
  }

  // A tab pinned in its Space, unloaded.
  {
    tabs::TabHandle handle = BackgroundWorkTabWithLogin();
    ASSERT_TRUE(handle.Get());
    GetPinnedTabs(browser())->PinInSpace(handle.Get());
    GetPinnedTabs(browser())->UnloadTabs({handle.Get()});
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return handle.Get()->GetContents()->WasDiscarded(); }));
    ExpectReloadsInWork(handle);
  }
}

// Switch to Tab and singleton tabs never land on another profile's tab: from
// Office, a page open in the Default Space opens anew in Work. Koan's
// settings stay the host's (#759), wherever they open.
IN_PROC_BROWSER_TEST_F(KoanRealProfileTabsBrowserTest,
                       SingletonsStayInTheProfile) {
  spaces_->SwitchTo(default_space_);
  content::WebContents* in_default = OpenNewTab(Page("/title2.html"));
  ASSERT_TRUE(in_default);
  ASSERT_TRUE(content::WaitForLoadStop(in_default));
  spaces_->SwitchTo(office_);

  ui_test_utils::TabAddedWaiter added(browser());
  ShowSingletonTab(browser(), Page("/title2.html"));
  content::WebContents* singleton = added.Wait();
  ASSERT_TRUE(singleton);
  EXPECT_NE(in_default, singleton);
  EXPECT_EQ(work(), ProfileOf(singleton));
  EXPECT_EQ(office_, SpaceOf(singleton));
  // A second one finds the Work tab.
  const int count = tabs()->count();
  ShowSingletonTab(browser(), Page("/title2.html"));
  EXPECT_EQ(count, tabs()->count());
  EXPECT_EQ(singleton, tabs()->GetActiveWebContents());

  // Switch to Tab.
  NavigateParams to_tab(browser(), Page("/title2.html"),
                        ui::PAGE_TRANSITION_TYPED);
  to_tab.disposition = WindowOpenDisposition::kSwitchToTab;
  ui_test_utils::NavigateToURL(&to_tab);
  EXPECT_NE(in_default, tabs()->GetActiveWebContents());
  EXPECT_EQ(work(), ProfileOf(tabs()->GetActiveWebContents()));

  // Settings: the host's.
  content::WebContents* settings =
      OpenNewTab(GURL(chrome::kChromeUISettingsURL));
  ASSERT_TRUE(settings);
  EXPECT_EQ(host(), ProfileOf(settings));
  // Other chrome:// pages are the Space's profile's (its history, its
  // extensions).
  content::WebContents* history = OpenNewTab(GURL(chrome::kChromeUIHistoryURL));
  ASSERT_TRUE(history);
  EXPECT_EQ(work(), ProfileOf(history));
}

// Window sync with a pinned Work tab in two windows: the other window's
// placeholder for it is in Work, and when the window with the page closes,
// the page itself moves into that placeholder's place (the audit's crash row
// 2: TabModel::DiscardContents()'s CHECK on the swap).
IN_PROC_BROWSER_TEST_F(KoanRealProfileTabsBrowserTest,
                       WindowSyncMovesAWorkPage) {
  BrowserWindowInterface* other = CreateBrowser(host());
  ASSERT_TRUE(WaitForSpaceCount(other, 2));
  KoanWorkspaceController* other_spaces = GetSpaces(other);
  std::optional<tab_groups::TabGroupId> other_office;
  for (const auto& info : other_spaces->GetSpaces()) {
    if (info.name == u"Office") {
      other_office = info.id;
    }
  }
  ASSERT_TRUE(other_office);
  other_spaces->SwitchTo(*other_office);
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      other, Page(), WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  content::WebContents* page =
      other->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(page);
  ASSERT_EQ(work(), ProfileOf(page));
  GetPinnedTabs(other)->PinInSpace(other->GetTabStripModel()->GetActiveTab());

  // This window's placeholder for it, in Work.
  std::string item;
  content::WebContents* placeholder = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    item = GetTabSessionData(page, kItemIdSessionKey);
    for (int i = 0; !item.empty() && i < tabs()->count(); ++i) {
      content::WebContents* each = tabs()->GetWebContentsAt(i);
      if (each != page && GetTabSessionData(each, kItemIdSessionKey) == item) {
        placeholder = each;
        return true;
      }
    }
    return false;
  }));
  EXPECT_EQ(work(), ProfileOf(placeholder));

  // The window with the page closes: the page moves here.
  CloseBrowserSynchronously(other);
  ASSERT_NE(TabStripModel::kNoTab, tabs()->GetIndexOfWebContents(page));
  EXPECT_EQ(work(), ProfileOf(page));
  EXPECT_EQ(Page(), page->GetLastCommittedURL());
}

// #756: a tab moved into a Space of another real profile reopens there, as
// a new tab in its place (TabModel::DiscardContents() can't take another
// profile's contents: tab_model.cc's CHECK). A Work tab moved to a Space of
// the host, then to one with a host container, and a host container's tab
// moved to Work, each end in the Space's profile and partition with their
// page; a host tab moved between host Spaces still reopens in place (#744).
IN_PROC_BROWSER_TEST_F(KoanRealProfileTabsBrowserTest,
                       MovesAcrossProfilesReopenInANewTab) {
  std::string box;
  {
    ScopedListPrefUpdate update(host()->GetPrefs(), prefs::kUserContainers);
    std::optional<containers::UserContainer> container =
        containers::AddUserContainer(update.Get(), u"Box");
    ASSERT_TRUE(container);
    box = containers::Serialize(container->id);
  }
  spaces_->CreateSpace(u"Boxed", u"", {}, box);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 3));
  const tab_groups::TabGroupId boxed = *spaces_->GetActiveSpace();
  content::WebContents* in_box = OpenNewTab(Page("/title2.html"));
  ASSERT_TRUE(in_box);
  ASSERT_TRUE(content::WaitForLoadStop(in_box));
  EXPECT_EQ(host(), ProfileOf(in_box));

  spaces_->SwitchTo(office_);
  content::WebContents* in_work = OpenNewTab(Page());
  ASSERT_TRUE(in_work);
  ASSERT_TRUE(content::WaitForLoadStop(in_work));
  tabs::TabInterface* work_tab = tabs::TabInterface::GetFromContents(in_work);
  // In their own Spaces, nothing to reopen.
  EXPECT_FALSE(MustReopenInSpaceProfile(work_tab, std::string()));
  EXPECT_FALSE(MustReopenInSpaceProfile(
      tabs::TabInterface::GetFromContents(in_box), box));

  // Work's tab to the Default Space (across profiles: a new tab), then to
  // the boxed one (within the host: the same tab, reopened in place); each
  // time active, in the host and the Space's partition there.
  for (const tab_groups::TabGroupId& to : {default_space_, boxed}) {
    const tabs::TabHandle before = work_tab->GetHandle();
    spaces_->MoveTabsToSpace({work_tab}, to);
    if (to == default_space_) {
      EXPECT_FALSE(before.Get());
    } else {
      EXPECT_EQ(work_tab, before.Get());
    }
    work_tab = tabs()->GetActiveTab();
    ASSERT_TRUE(work_tab);
    EXPECT_EQ(to, work_tab->GetGroup());
    EXPECT_EQ(host(), ProfileOf(work_tab->GetContents()));
    EXPECT_EQ(
        containers::SpaceContainerFromString(spaces_->GetSpaceContainer(to)),
        containers::ContainerOf(work_tab->GetContents()));
    EXPECT_FALSE(
        MustReopenInSpaceProfile(work_tab, spaces_->GetSpaceContainer(to)));
    ASSERT_TRUE(content::WaitForLoadStop(work_tab->GetContents()));
    EXPECT_EQ(Page(), work_tab->GetContents()->GetLastCommittedURL());
    // The next updates leave it.
    content::RunAllTasksUntilIdle();
    EXPECT_EQ(work_tab, tabs()->GetActiveTab());
  }

  // The host container's tab to Work: in Work's profile.
  tabs::TabInterface* box_tab = tabs::TabInterface::GetFromContents(in_box);
  spaces_->MoveTabsToSpace({box_tab}, office_);
  box_tab = tabs()->GetActiveTab();
  ASSERT_TRUE(box_tab);
  EXPECT_EQ(office_, box_tab->GetGroup());
  EXPECT_EQ(work(), ProfileOf(box_tab->GetContents()));
  EXPECT_EQ(std::nullopt, containers::ContainerOf(box_tab->GetContents()));
  ASSERT_TRUE(content::WaitForLoadStop(box_tab->GetContents()));
  EXPECT_EQ(Page("/title2.html"),
            box_tab->GetContents()->GetLastCommittedURL());

  // A host tab moved between host Spaces still reopens in place, as #744
  // has it: into the boxed Space's container.
  spaces_->SwitchTo(default_space_);
  content::WebContents* plain = OpenNewTab(Page("/title3.html"));
  ASSERT_TRUE(plain);
  ASSERT_TRUE(content::WaitForLoadStop(plain));
  tabs::TabInterface* plain_tab = tabs::TabInterface::GetFromContents(plain);
  spaces_->MoveTabsToSpace({plain_tab}, boxed);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return containers::ContainerOf(plain_tab->GetContents()) ==
           containers::SpaceContainerFromString(box);
  }));
  EXPECT_EQ(host(), ProfileOf(plain_tab->GetContents()));
}

// Off: every tab is the window's, the URL bar still navigates in place, and
// a discarded tab reloads.
class KoanRealProfileTabsOffBrowserTest : public InProcessBrowserTest {
 public:
  KoanRealProfileTabsOffBrowserTest() {
    features_.InitAndDisableFeature(features::kKoanRealProfiles);
  }

 private:
  base::test::ScopedFeatureList features_;
};

IN_PROC_BROWSER_TEST_F(KoanRealProfileTabsOffBrowserTest, TabsAreTheWindows) {
  ASSERT_TRUE(embedded_test_server()->Start());
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  KoanWorkspaceController* spaces = GetSpaces(browser());
  spaces->CreateSpace(u"Office", u"", {});
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  Profile* host = browser()->GetProfile();
  TabStripModel* tab_strip = browser()->GetTabStripModel();

  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), embedded_test_server()->GetURL("/title1.html"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  content::WebContents* tab = tab_strip->GetActiveWebContents();
  EXPECT_EQ(host, ProfileOf(tab));
  const int count = tab_strip->count();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/title2.html")));
  EXPECT_EQ(count, tab_strip->count());
  EXPECT_EQ(tab, tab_strip->GetActiveWebContents());

  // Discarded in the background, it comes back the host's.
  const tabs::TabHandle handle =
      tabs::TabInterface::GetFromContents(tab)->GetHandle();
  spaces->SwitchTo(spaces->GetSpaces()[0].id);
  UnloadTab(tab);
  ASSERT_TRUE(handle.Get()->GetContents()->WasDiscarded());
  EXPECT_EQ(host, ProfileOf(handle.Get()->GetContents()));
}

}  // namespace koan
