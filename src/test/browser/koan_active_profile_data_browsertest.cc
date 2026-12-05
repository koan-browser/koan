// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// A profile's bookmarks, reading list and history follow the active Space's
// real profile (#784, tracker #742, .agent/notes/upstream/real-profiles.md,
// step 5): with features::kKoanRealProfiles on, Cmd+D, the bookmark bubble
// and Move to Reading List write the tab's profile's; the bookmarks bar, the
// app menu's Bookmarks and History, the Reading List, bookmarks and history
// side panels and the Library's History show the active Space's; the tab
// auto-closer keeps a closed tab with its profile; a page's notification
// names its Space. Nothing crosses profiles. Off, everything stays the
// window's.

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/command_line.h"
#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/time/time.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/notifications/notification_display_service_tester.h"
#include "chrome/browser/notifications/notification_handler.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/reading_list/reading_list_model_factory.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/ui/bookmarks/bookmark_tab_helper.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_id.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_key.h"
#include "chrome/browser/ui/side_panel/side_panel_registry.h"
#include "chrome/browser/ui/side_panel/side_panel_ui.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/ui_features.h"
#include "chrome/browser/ui/views/bookmarks/bookmark_bar_view.h"
#include "chrome/browser/ui/views/bookmarks/bookmark_bubble_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/browser/bookmark_node.h"
#include "components/bookmarks/browser/bookmark_utils.h"
#include "components/bookmarks/test/bookmark_test_helpers.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/history/core/browser/history_service.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/prefs/pref_service.h"
#include "components/reading_list/core/reading_list_entry.h"
#include "components/reading_list/core/reading_list_model.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/sessions/core/tab_restore_types.h"
#include "components/tabs/public/tab_interface.h"
#include "components/url_formatter/elide_url.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/koan_switches.h"
#include "koan/browser/koan_tab_auto_close.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_active_profile.h"
#include "koan/browser/ui/views/koan_active_profile_controller.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_library.h"
#include "koan/browser/ui/views/koan_library_ui.h"
#include "koan/browser/ui/views/koan_library_view.h"
#include "koan/browser/ui/views/koan_page_notifications.h"
#include "koan/browser/ui/views/koan_space_containers.h"
#include "koan/browser/ui/views/koan_space_profiles.h"
#include "koan/browser/ui/views/koan_tab_auto_closer.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/message_center/public/cpp/notification.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/test/views_test_utils.h"
#include "ui/views/view_utils.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace koan {

namespace {

Profile* ProfileOf(content::WebContents* contents) {
  return contents ? Profile::FromBrowserContext(contents->GetBrowserContext())
                  : nullptr;
}

bookmarks::BookmarkModel* Bookmarks(Profile* profile) {
  return BookmarkModelFactory::GetForBrowserContext(profile);
}

ReadingListModel* ReadingList(Profile* profile) {
  return ReadingListModelFactory::GetForBrowserContext(profile);
}

// Collects the Library rows under `view`: each row's title and subtitle.
void CollectRows(views::View* view, std::vector<std::u16string>& rows) {
  if (auto* row = views::AsViewClass<KoanLibraryRow>(view)) {
    rows.push_back(base::StrCat({row->GetTitle(), u" ", row->GetSubtitle()}));
    return;
  }
  for (views::View* child : view->children()) {
    CollectRows(child, rows);
  }
}

// Chromium's own notification test page (chrome/test/data/notifications).
constexpr char kNotificationPage[] =
    "/notifications/platform_notification_service.html";

class KoanActiveProfileDataBrowserTest : public InProcessBrowserTest {
 public:
  KoanActiveProfileDataBrowserTest() {
    features_.InitWithFeatures(
        {features::kKoanRealProfiles, ::features::kByDateHistoryInSidePanel},
        {});
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    // The tab auto-closer's limit: a second.
    command_line->AppendSwitchASCII(switches::kAutoCloseTabsAfter, "1");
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
    work_dir_ = *dir;
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return real_profiles::GetLoadedProfile(work_dir_) != nullptr; }));
    work_ = real_profiles::GetLoadedProfile(work_dir_);
    spaces_->CreateSpace(u"Office", u"", {}, std::string(), work_dir_);
    ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
    office_ = *spaces_->GetActiveSpace();
    ASSERT_NE(office_, default_space_);
    ASSERT_TRUE(
        base::test::RunUntil([&] { return Active()->profile() == work(); }));
    for (Profile* profile : {host(), work()}) {
      ui_test_utils::WaitForHistoryToLoad(HistoryServiceFactory::GetForProfile(
          profile, ServiceAccessType::EXPLICIT_ACCESS));
      bookmarks::test::WaitForBookmarkModelToLoad(Bookmarks(profile));
      ASSERT_TRUE(
          base::test::RunUntil([&] { return ReadingList(profile)->loaded(); }));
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
  BrowserView* browser_view() {
    return BrowserView::GetBrowserViewForBrowser(browser());
  }
  KoanBrowserViewController* controller() {
    return KoanBrowserViewController::From(browser_view());
  }
  KoanActiveProfileController* Active() {
    return controller()->active_profile();
  }

  GURL PageOn(const std::string& page_host,
              const std::string& path = "/title1.html") {
    return embedded_test_server()->GetURL(page_host, path);
  }

  // Opens `url` in a new foreground tab of the active Space, typed.
  content::WebContents* Open(const GURL& url) {
    NavigateParams params(browser(), url, ui::PAGE_TRANSITION_TYPED);
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
    ui_test_utils::NavigateToURL(&params);
    return params.navigated_or_inserted_contents;
  }

  // Switches Space and waits for the window to show its profile.
  void ShowSpace(const tab_groups::TabGroupId& space, Profile* profile) {
    spaces_->SwitchTo(space);
    ASSERT_TRUE(
        base::test::RunUntil([&] { return Active()->profile() == profile; }));
  }

  // Lets posted tasks (the side panels' reload) run.
  void RunPostedTasks() {
    base::RunLoop loop;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, loop.QuitClosure());
    loop.Run();
  }

  void Wait(base::TimeDelta delay) {
    base::RunLoop loop;
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, loop.QuitClosure(), delay);
    loop.Run();
  }

  // The bookmarks bar's button titled `title`, laid out.
  views::LabelButton* BarButton(const std::u16string& title) {
    BookmarkBarView* bar = browser_view()->bookmark_bar();
    if (!bar) {
      return nullptr;
    }
    views::test::RunScheduledLayout(bar);
    for (views::View* child : bar->children()) {
      auto* button = views::AsViewClass<views::LabelButton>(child);
      if (button && button->GetText() == title) {
        return button;
      }
    }
    return nullptr;
  }

  // The Library's History rows, as "title subtitle".
  std::vector<std::u16string> LibraryRows() {
    std::vector<std::u16string> rows;
    if (KoanLibraryView* view = controller()->library()->view()) {
      CollectRows(view, rows);
    }
    return rows;
  }
  bool LibraryLists(const std::string& page_host) {
    for (const std::u16string& row : LibraryRows()) {
      if (row.find(base::UTF8ToUTF16(page_host)) != std::u16string::npos) {
        return true;
      }
    }
    return false;
  }

  raw_ptr<KoanWorkspaceController> spaces_ = nullptr;
  tab_groups::TabGroupId default_space_ = tab_groups::TabGroupId::CreateEmpty();
  tab_groups::TabGroupId office_ = tab_groups::TabGroupId::CreateEmpty();
  std::string work_dir_;

 private:
  base::test::ScopedFeatureList features_;
  raw_ptr<Profile> work_ = nullptr;
};

}  // namespace

// Cmd+D (Bookmark This Page) bookmarks a tab into its own profile, and the
// star (the tab's BookmarkTabHelper) agrees.
IN_PROC_BROWSER_TEST_F(KoanActiveProfileDataBrowserTest,
                       BookmarkThisPageIsTheTabsProfiles) {
  const GURL work_page = PageOn("work.example");
  content::WebContents* work_tab = Open(work_page);
  ASSERT_EQ(work(), ProfileOf(work_tab));
  EXPECT_EQ(work(), TabDataProfile(browser(), nullptr));
  EXPECT_TRUE(chrome::CanBookmarkCurrentTab(browser()));
  chrome::BookmarkCurrentTab(browser());
  EXPECT_TRUE(Bookmarks(work())->IsBookmarked(work_page));
  EXPECT_FALSE(Bookmarks(host())->IsBookmarked(work_page));
  EXPECT_TRUE(BookmarkTabHelper::FromWebContents(work_tab)->is_starred());

  ShowSpace(default_space_, host());
  const GURL home_page = PageOn("home.example");
  ASSERT_EQ(host(), ProfileOf(Open(home_page)));
  EXPECT_EQ(host(), TabDataProfile(browser(), nullptr));
  chrome::BookmarkCurrentTab(browser());
  EXPECT_TRUE(Bookmarks(host())->IsBookmarked(home_page));
  EXPECT_FALSE(Bookmarks(work())->IsBookmarked(home_page));
}

// The bookmark bubble edits the tab's profile's bookmark: its Remove takes
// it out of that profile only, though the host has the same page.
IN_PROC_BROWSER_TEST_F(KoanActiveProfileDataBrowserTest,
                       BookmarkBubbleEditsTheTabsProfiles) {
  const GURL page = PageOn("both.example");
  bookmarks::AddIfNotBookmarked(Bookmarks(host()), page, u"Host's");
  ASSERT_EQ(work(), ProfileOf(Open(page)));
  bookmarks::AddIfNotBookmarked(Bookmarks(work()), page, u"Work's");
  BrowserWindow::FromBrowser(browser())->ShowBookmarkBubble(
      page, /*already_bookmarked=*/true);
  ASSERT_TRUE(BookmarkBubbleView::bookmark_bubble());
  // Remove.
  BookmarkBubbleView::bookmark_bubble()->CancelDialog();
  EXPECT_FALSE(Bookmarks(work())->IsBookmarked(page));
  EXPECT_TRUE(Bookmarks(host())->IsBookmarked(page));
}

// Move to Reading List and marking a page read use the tab's profile's
// reading list.
IN_PROC_BROWSER_TEST_F(KoanActiveProfileDataBrowserTest,
                       ReadingListIsTheTabsProfiles) {
  const GURL page = PageOn("read.example");
  ASSERT_EQ(work(), ProfileOf(Open(page)));
  EXPECT_TRUE(chrome::CanMoveActiveTabToReadLater(browser()));
  chrome::MoveCurrentTabToReadLater(browser());
  ASSERT_TRUE(ReadingList(work())->GetEntryByURL(page));
  EXPECT_FALSE(ReadingList(host())->GetEntryByURL(page));
  EXPECT_TRUE(chrome::IsCurrentTabUnreadInReadLater(browser()));
  EXPECT_TRUE(chrome::MarkCurrentTabAsReadInReadLater(browser()));
  EXPECT_TRUE(ReadingList(work())->GetEntryByURL(page)->IsRead());

  // In a Default tab, the host's list, which hasn't the page.
  ShowSpace(default_space_, host());
  ASSERT_EQ(host(), ProfileOf(Open(page)));
  EXPECT_FALSE(chrome::IsCurrentTabUnreadInReadLater(browser()));
  EXPECT_FALSE(chrome::MarkCurrentTabAsReadInReadLater(browser()));
}

// The bookmarks bar, and the menus it opens and the app menu's Bookmarks
// (made over ActiveProfileWindowOf()), list the active Space's profile's
// bookmarks; a Space switch flips them.
IN_PROC_BROWSER_TEST_F(KoanActiveProfileDataBrowserTest,
                       BookmarksBarIsTheSpacesProfiles) {
  bookmarks::BookmarkModel* work_marks = Bookmarks(work());
  work_marks->AddURL(work_marks->bookmark_bar_node(), 0, u"Work mark",
                     PageOn("work.example"));
  bookmarks::BookmarkModel* home_marks = Bookmarks(host());
  home_marks->AddURL(home_marks->bookmark_bar_node(), 0, u"Home mark",
                     PageOn("home.example"));
  // Zen's bookmarks toolbar (off by default in Koan).
  host()->GetPrefs()->SetBoolean(prefs::kBookmarksBarShow, true);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return browser_view()->bookmark_bar() != nullptr; }));
  BookmarkBarView* bar = browser_view()->bookmark_bar();

  ASSERT_EQ(office_, spaces_->GetActiveSpace());
  EXPECT_EQ(work(), bar->browser()->GetProfile());
  EXPECT_EQ(work(), ActiveProfileWindowOf(browser())->GetProfile());
  // The window behind it is still the window.
  EXPECT_EQ(browser()->GetTabStripModel(), bar->browser()->GetTabStripModel());
  EXPECT_TRUE(base::test::RunUntil([&] { return BarButton(u"Work mark"); }));
  EXPECT_FALSE(BarButton(u"Home mark"));

  ShowSpace(default_space_, host());
  EXPECT_EQ(browser(), bar->browser());
  EXPECT_EQ(browser(), ActiveProfileWindowOf(browser()));
  EXPECT_TRUE(base::test::RunUntil([&] { return BarButton(u"Home mark"); }));
  EXPECT_FALSE(BarButton(u"Work mark"));

  // A bookmark added to the profile shown comes on the bar.
  ShowSpace(office_, work());
  work_marks->AddURL(work_marks->bookmark_bar_node(), 1, u"Later mark",
                     PageOn("later.example"));
  EXPECT_TRUE(base::test::RunUntil([&] { return BarButton(u"Later mark"); }));
}

// The Reading List, bookmarks and history (by date, and Journeys where it is
// supported) side panels are made in the
// active Space's profile, and an open one is shown again in the other
// profile after a Space switch.
IN_PROC_BROWSER_TEST_F(KoanActiveProfileDataBrowserTest,
                       SidePanelsAreTheSpacesProfiles) {
  SidePanelUI* side_panel = SidePanelUI::From(browser());
  ASSERT_TRUE(side_panel);
  side_panel->DisableAnimationsForTesting();
  side_panel->SetNoDelaysForTesting(true);
  // History clusters (Journeys, the app menu's "Show history in side
  // panel") only where it is supported.
  std::vector<SidePanelEntryId> ids = {SidePanelEntryId::kReadingList,
                                       SidePanelEntryId::kBookmarks,
                                       SidePanelEntryId::kHistory};
  if (SidePanelRegistry::From(browser())->GetEntryForKey(
          SidePanelEntryKey(SidePanelEntryId::kHistoryClusters))) {
    ids.push_back(SidePanelEntryId::kHistoryClusters);
  }
  for (const SidePanelEntryId id : ids) {
    SCOPED_TRACE(static_cast<int>(id));
    EXPECT_EQ(work(), ProfileOf(side_panel->GetWebContentsForTest(id)));
  }
  ShowSpace(default_space_, host());
  RunPostedTasks();
  for (const SidePanelEntryId id : ids) {
    SCOPED_TRACE(static_cast<int>(id));
    EXPECT_EQ(host(), ProfileOf(side_panel->GetWebContentsForTest(id)));
  }

  // Open, it shows again after the switch.
  side_panel->Show(SidePanelEntryId::kReadingList);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return side_panel->IsSidePanelEntryShowing(
        SidePanelEntryKey(SidePanelEntryId::kReadingList));
  }));
  ShowSpace(office_, work());
  RunPostedTasks();
  EXPECT_TRUE(base::test::RunUntil([&] {
    return side_panel->IsSidePanelEntryShowing(
        SidePanelEntryKey(SidePanelEntryId::kReadingList));
  }));
  EXPECT_EQ(work(), ProfileOf(side_panel->GetWebContentsForTest(
                        SidePanelEntryId::kReadingList)));
}

// The app menu's History lists the closed tabs of the active Space's
// profile only (the window's recently closed list holds every profile's).
IN_PROC_BROWSER_TEST_F(KoanActiveProfileDataBrowserTest,
                       RecentlyClosedIsTheSpacesProfiles) {
  sessions::TabRestoreService* restore =
      TabRestoreServiceFactory::GetForProfile(host());
  ASSERT_TRUE(restore);
  restore->LoadTabsFromLastSession();
  ASSERT_TRUE(base::test::RunUntil([&] { return restore->IsLoaded(); }));

  const GURL work_page = PageOn("work.example");
  const GURL home_page = PageOn("home.example");
  const auto close = [&](const GURL& url) {
    content::WebContents* contents = Open(url);
    ASSERT_TRUE(contents);
    // Koan puts a new tab in its Space in a posted task.
    ASSERT_TRUE(base::test::RunUntil([&] {
      tabs::TabInterface* tab =
          tabs::TabInterface::MaybeGetFromContents(contents);
      return tab && tab->GetGroup().has_value();
    }));
    tabs()->CloseWebContentsAt(tabs()->GetIndexOfWebContents(contents),
                               TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  };
  close(work_page);
  ShowSpace(default_space_, host());
  close(home_page);

  const auto entry_of = [&](const GURL& url) -> sessions::tab_restore::Entry* {
    for (const auto& entry : restore->entries()) {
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
  };
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return entry_of(work_page) && entry_of(home_page); }));
  EXPECT_TRUE(IsClosedTabOfProfile(entry_of(work_page)->extra_data, work()));
  EXPECT_TRUE(IsClosedTabOfProfile(entry_of(home_page)->extra_data, host()));

  EXPECT_TRUE(HidesRecentlyClosedEntry(browser(), *entry_of(work_page)));
  EXPECT_FALSE(HidesRecentlyClosedEntry(browser(), *entry_of(home_page)));
  ShowSpace(office_, work());
  EXPECT_FALSE(HidesRecentlyClosedEntry(browser(), *entry_of(work_page)));
  EXPECT_TRUE(HidesRecentlyClosedEntry(browser(), *entry_of(home_page)));
}

// The Library's History lists the active Space's profile's history, and
// follows a Space switch while it is open.
IN_PROC_BROWSER_TEST_F(KoanActiveProfileDataBrowserTest,
                       LibraryHistoryIsTheSpacesProfiles) {
  ASSERT_EQ(work(), ProfileOf(Open(PageOn("work-visit.example"))));
  ShowSpace(default_space_, host());
  ASSERT_EQ(host(), ProfileOf(Open(PageOn("home-visit.example"))));
  ShowSpace(office_, work());

  KoanLibraryController* library = controller()->library();
  ASSERT_TRUE(library && library->IsAvailable());
  library->Toggle(LibrarySection::kHistory);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return LibraryLists("work-visit.example"); }));
  EXPECT_FALSE(LibraryLists("home-visit.example"));

  ShowSpace(default_space_, host());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return LibraryLists("home-visit.example") &&
           !LibraryLists("work-visit.example");
  }));
}

// A tab the auto-closer closes is kept with its own profile: that
// profile's Library lists it, its Reopen takes it off that list, and
// deleting that profile's history of the page forgets it.
IN_PROC_BROWSER_TEST_F(KoanActiveProfileDataBrowserTest,
                       AutoClosedTabsKeepTheirProfile) {
  // Two Work tabs in the background.
  const GURL kept = PageOn("idle-kept.example");
  const GURL reopened = PageOn("idle-reopened.example");
  for (const GURL& page : {kept, reopened}) {
    chrome::AddTabAt(browser(), page, -1, /*foreground=*/false);
    content::WebContents* idle = tabs()->GetWebContentsAt(tabs()->count() - 1);
    ASSERT_TRUE(content::WaitForLoadStop(idle));
    ASSERT_EQ(work(), ProfileOf(idle));
    ASSERT_TRUE(base::test::RunUntil([&] {
      tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(idle);
      return tab && tab->GetGroup().has_value();
    }));
  }
  const auto has_tab = [&](const GURL& page) {
    for (int i = 0; i < tabs()->count(); ++i) {
      if (tabs()->GetWebContentsAt(i)->GetLastCommittedURL() == page) {
        return true;
      }
    }
    return false;
  };
  // Older than the switch's second, then the setting on (the notice shown).
  Wait(base::Milliseconds(1500));
  host()->GetPrefs()->SetTime(prefs::kAutoCloseNoticeTime,
                              base::Time::Now() - base::Hours(1));
  host()->GetPrefs()->SetInteger(prefs::kAutoCloseTabsAfterHours, 12);
  KoanTabAutoCloser* closer = controller()->tab_auto_closer();
  ASSERT_TRUE(closer);
  closer->CheckNowForTesting();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !has_tab(kept) && !has_tab(reopened); }));

  // Kept with Work, not with the host.
  std::vector<auto_close::ClosedTab> closed = GetAutoClosedTabs(work());
  ASSERT_EQ(2u, closed.size());
  EXPECT_TRUE(GetAutoClosedTabs(host()).empty());

  // The Library's Reopen, from Work's list.
  const auto it =
      std::ranges::find(closed, reopened, &auto_close::ClosedTab::url);
  ASSERT_NE(it, closed.end());
  ASSERT_TRUE(ReopenAutoClosedTab(browser(), work(), it->id,
                                  /*background=*/true));
  ASSERT_TRUE(base::test::RunUntil([&] { return has_tab(reopened); }));
  closed = GetAutoClosedTabs(work());
  ASSERT_EQ(1u, closed.size());
  EXPECT_EQ(kept, closed[0].url);

  // The host's history of the page deleted: Work's closed tab stays.
  HistoryServiceFactory::GetForProfile(host(),
                                       ServiceAccessType::EXPLICIT_ACCESS)
      ->DeleteURLs({kept});
  Wait(base::Milliseconds(500));
  EXPECT_EQ(1u, GetAutoClosedTabs(work()).size());
  // Work's: forgotten.
  HistoryServiceFactory::GetForProfile(work(),
                                       ServiceAccessType::EXPLICIT_ACCESS)
      ->DeleteURLs({kept});
  EXPECT_TRUE(
      base::test::RunUntil([&] { return GetAutoClosedTabs(work()).empty(); }));
}

// A page of a real profile names its Space in its notifications; a Default
// page's are as upstream has them.
IN_PROC_BROWSER_TEST_F(KoanActiveProfileDataBrowserTest,
                       NotificationsNameTheirSpace) {
  const GURL page = embedded_test_server()->GetURL(kNotificationPage);
  for (Profile* profile : {host(), work()}) {
    HostContentSettingsMapFactory::GetForProfile(profile)
        ->SetContentSettingDefaultScope(page, GURL(),
                                        ContentSettingsType::NOTIFICATIONS,
                                        CONTENT_SETTING_ALLOW);
  }
  const std::u16string site = url_formatter::FormatOriginForSecurityDisplay(
      url::Origin::Create(page),
      url_formatter::SchemeDisplay::OMIT_HTTP_AND_HTTPS);

  NotificationDisplayServiceTester work_notifications(work());
  content::WebContents* work_tab = Open(page);
  ASSERT_EQ(work(), ProfileOf(work_tab));
  ASSERT_TRUE(content::ExecJs(work_tab, "new Notification('Work mail')"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !work_notifications
                .GetDisplayedNotificationsForType(
                    NotificationHandler::Type::WEB_NON_PERSISTENT)
                .empty();
  }));
  EXPECT_EQ(PageNotificationContext(site, u"Office"),
            work_notifications
                .GetDisplayedNotificationsForType(
                    NotificationHandler::Type::WEB_NON_PERSISTENT)
                .back()
                .context_message());

  NotificationDisplayServiceTester home_notifications(host());
  ShowSpace(default_space_, host());
  content::WebContents* home_tab = Open(page);
  ASSERT_EQ(host(), ProfileOf(home_tab));
  ASSERT_TRUE(content::ExecJs(home_tab, "new Notification('Home mail')"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !home_notifications
                .GetDisplayedNotificationsForType(
                    NotificationHandler::Type::WEB_NON_PERSISTENT)
                .empty();
  }));
  EXPECT_EQ(std::u16string(),
            home_notifications
                .GetDisplayedNotificationsForType(
                    NotificationHandler::Type::WEB_NON_PERSISTENT)
                .back()
                .context_message());
}

class KoanActiveProfileDataFlagOffBrowserTest : public InProcessBrowserTest {
 public:
  KoanActiveProfileDataFlagOffBrowserTest() {
    features_.InitAndDisableFeature(features::kKoanRealProfiles);
  }

 private:
  base::test::ScopedFeatureList features_;
};

// Off, bookmarks, the reading list, the bar and the recently closed tabs are
// the window's.
IN_PROC_BROWSER_TEST_F(KoanActiveProfileDataFlagOffBrowserTest,
                       EverythingStaysTheWindows) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  Profile* profile = browser()->GetProfile();
  bookmarks::test::WaitForBookmarkModelToLoad(Bookmarks(profile));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>Off</title>")));
  EXPECT_EQ(profile, TabDataProfile(browser(), nullptr));
  EXPECT_EQ(browser(), ActiveProfileWindowOf(browser()));
  profile->GetPrefs()->SetBoolean(prefs::kBookmarksBarShow, true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return BrowserView::GetBrowserViewForBrowser(browser())->bookmark_bar() !=
           nullptr;
  }));
  EXPECT_EQ(browser(), BrowserView::GetBrowserViewForBrowser(browser())
                           ->bookmark_bar()
                           ->browser());
  sessions::TabRestoreService* restore =
      TabRestoreServiceFactory::GetForProfile(profile);
  ASSERT_TRUE(restore);
  restore->LoadTabsFromLastSession();
  ASSERT_TRUE(base::test::RunUntil([&] { return restore->IsLoaded(); }));
  ASSERT_TRUE(embedded_test_server()->Start());
  NavigateParams params(browser(),
                        embedded_test_server()->GetURL("/title1.html"),
                        ui::PAGE_TRANSITION_TYPED);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  ui_test_utils::NavigateToURL(&params);
  content::WebContents* contents = params.navigated_or_inserted_contents;
  ASSERT_TRUE(contents);
  // Koan puts a new tab in its Space in a posted task.
  ASSERT_TRUE(base::test::RunUntil([&] {
    tabs::TabInterface* tab =
        tabs::TabInterface::MaybeGetFromContents(contents);
    return tab && tab->GetGroup().has_value();
  }));
  TabStripModel* tabs = browser()->GetTabStripModel();
  tabs->CloseWebContentsAt(tabs->GetIndexOfWebContents(contents),
                           TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !restore->entries().empty(); }));
  EXPECT_FALSE(
      HidesRecentlyClosedEntry(browser(), *restore->entries().front()));
}

}  // namespace koan
