// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// The session keeps each tab in its profile (#752, tracker #742,
// .agent/notes/upstream/real-profiles.md): with features::kKoanRealProfiles
// on, a tab of a Space's real profile in a host window is recorded in the
// window's (the host's) session with its profile, and comes back in that
// profile after a restart, a crash, from Recently Closed and through window
// sync; a tab whose profile is gone doesn't come back. Off, every tab is the
// window's, as before. PRE_ tests run in a browser that is then closed, and
// the main test in the next one on the same "User Data".

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/exit_type_service.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/sessions/tab_restore_service_load_waiter.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabrestore.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/serialized_user_agent_override.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/sessions/core/tab_restore_types.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_pinned_tabs.h"
#include "koan/browser/ui/views/koan_session_data.h"
#include "koan/browser/ui/views/koan_space_profiles.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace koan {

namespace {

// The folders the PRE_ steps make their profiles in: a fresh "User Data"
// has only Default, so Chromium numbers the next ones from 1.
constexpr char kWorkDir[] = "Profile 1";
constexpr char kPlayDir[] = "Profile 2";

// The window sync item id of a synced tab (koan_window_sync_items.cc).
constexpr char kItemIdSessionKey[] = "koan.window_sync.item";

GURL VersionUrl() {
  return GURL("chrome://version/");
}
GURL UrlsUrl() {
  return GURL("chrome://chrome-urls/");
}
GURL CreditsUrl() {
  return GURL("chrome://credits/");
}

Profile* ProfileOf(content::WebContents* contents) {
  return contents ? Profile::FromBrowserContext(contents->GetBrowserContext())
                  : nullptr;
}

// Whether `service`'s Recently Closed has a tab at `url` on its own or in a
// closed window.
bool HasClosedTab(const sessions::TabRestoreService& service, const GURL& url) {
  const auto at = [&url](const sessions::tab_restore::Tab& tab) {
    for (const sessions::SerializedNavigationEntry& navigation :
         tab.navigations) {
      if (navigation.virtual_url() == url) {
        return true;
      }
    }
    return false;
  };
  for (const std::unique_ptr<sessions::tab_restore::Entry>& entry :
       service.entries()) {
    if (entry->type == sessions::tab_restore::Type::TAB &&
        at(static_cast<const sessions::tab_restore::Tab&>(*entry))) {
      return true;
    }
    if (entry->type == sessions::tab_restore::Type::WINDOW) {
      for (const std::unique_ptr<sessions::tab_restore::Tab>& tab :
           static_cast<const sessions::tab_restore::Window&>(*entry).tabs) {
        if (at(*tab)) {
          return true;
        }
      }
    }
  }
  return false;
}

class KoanRealProfileSessionBrowserTest : public InProcessBrowserTest {
 public:
  KoanRealProfileSessionBrowserTest() {
    features_.InitAndEnableFeature(features::kKoanRealProfiles);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    SessionStartupPref::SetStartupPref(
        host(), SessionStartupPref(SessionStartupPref::LAST));
    ASSERT_TRUE(embedded_test_server()->Start());
  }

 protected:
  Profile* host() { return browser()->GetProfile(); }
  TabStripModel* tabs() { return browser()->GetTabStripModel(); }

  // Settings' New Profile, loaded; its folder in `dir`.
  Profile* Create(const std::u16string& name, std::string* dir) {
    const std::optional<std::string> made = CreateSpaceProfile(host(), name);
    if (!made) {
      return nullptr;
    }
    *dir = *made;
    if (!base::test::RunUntil([&] {
          return real_profiles::GetLoadedProfile(*made) != nullptr;
        })) {
      return nullptr;
    }
    return real_profiles::GetLoadedProfile(*made);
  }

  // A new Space named `name` with `profile` (a folder, or empty for
  // Default), shown.
  tab_groups::TabGroupId NewSpace(BrowserWindowInterface* browser,
                                  const std::u16string& name,
                                  const std::string& profile) {
    KoanWorkspaceController* spaces = GetSpaces(browser);
    const size_t count = spaces->GetSpaces().size();
    spaces->CreateSpace(name, u"", {}, std::string(), profile);
    EXPECT_TRUE(WaitForSpaceCount(browser, count + 1));
    return *spaces->GetActiveSpace();
  }

  std::optional<KoanWorkspaceController::SpaceInfo> SpaceNamed(
      BrowserWindowInterface* browser,
      const std::u16string& name) {
    for (const auto& space : GetSpaces(browser)->GetSpaces()) {
      if (space.name == name) {
        return space;
      }
    }
    return std::nullopt;
  }

  // Opens `url` in a new tab of the shown Space, loaded.
  content::WebContents* OpenTab(BrowserWindowInterface* browser,
                                const GURL& url) {
    if (!ui_test_utils::NavigateToURLWithDisposition(
            browser, url, WindowOpenDisposition::kNewForegroundTab,
            ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP)) {
      return nullptr;
    }
    return browser->GetTabStripModel()->GetActiveWebContents();
  }

  // Loads `url` in `contents`, the active tab.
  void Load(content::WebContents* contents, const GURL& url) {
    ASSERT_EQ(contents, tabs()->GetActiveWebContents());
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  }

  // The window's tab showing `url` (loaded or not), or null.
  content::WebContents* TabAt(BrowserWindowInterface* browser,
                              const GURL& url) {
    TabStripModel* model = browser->GetTabStripModel();
    for (int i = 0; i < model->count(); ++i) {
      if (model->GetWebContentsAt(i)->GetVisibleURL() == url) {
        return model->GetWebContentsAt(i);
      }
    }
    return nullptr;
  }

  std::optional<tab_groups::TabGroupId> SpaceOf(
      content::WebContents* contents) {
    tabs::TabInterface* tab =
        contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
    return tab ? tab->GetGroup() : std::nullopt;
  }

  // The cookies the server sees from `contents`, loaded with this run's
  // server (cookies don't depend on the port).
  std::string CookiesSentBy(content::WebContents* contents) {
    tabs()->ActivateTabAt(tabs()->GetIndexOfWebContents(contents));
    EXPECT_TRUE(ui_test_utils::NavigateToURL(
        browser(), embedded_test_server()->GetURL("/echoheader?Cookie")));
    return content::EvalJs(contents, "document.body.innerText").ExtractString();
  }

  // Three tabs, one per profile, each with a cookie of its own and a
  // history of three pages: the cookie page, then two chrome:// pages. The
  // last navigation of each comes after a session save, so it is in the
  // session file only as a per-tab command (#752's split: upstream sent
  // those of a real profile's tab to that profile's SessionService, which
  // dropped them).
  void SetUpThreeProfiles() {
    ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
    std::string work_dir;
    std::string play_dir;
    ASSERT_TRUE(Create(u"Work", &work_dir));
    ASSERT_TRUE(Create(u"Play", &play_dir));
    ASSERT_EQ(kWorkDir, work_dir);
    ASSERT_EQ(kPlayDir, play_dir);

    struct Step {
      std::u16string space;
      std::string profile;
      std::string cookie;
      GURL last;
    };
    const Step steps[] = {
        {u"Home", "", "home", CreditsUrl()},
        {u"Office", kWorkDir, "work", UrlsUrl()},
        {u"Games", kPlayDir, "play", VersionUrl()},
    };
    // Each tab with the page it ends on.
    std::vector<std::pair<content::WebContents*, GURL>> opened;
    for (const Step& step : steps) {
      NewSpace(browser(), step.space, step.profile);
      content::WebContents* tab = OpenTab(
          browser(), embedded_test_server()->GetURL(
                         "/set-cookie?" + step.cookie + "=1;Max-Age=3600"));
      ASSERT_TRUE(tab);
      EXPECT_EQ(step.profile, real_profiles::DirOf(ProfileOf(tab)));
      Load(tab, step.last == VersionUrl() ? UrlsUrl() : VersionUrl());
      opened.emplace_back(tab, step.last);
    }
    // Settled, then saved (a full rebuild of the session file).
    base::RunLoop().RunUntilIdle();
    FlushSession(browser());
    // The last navigations, after the rebuild.
    for (const auto& [tab, last] : opened) {
      tabs()->ActivateTabAt(tabs()->GetIndexOfWebContents(tab));
      Load(tab, last);
    }
    base::RunLoop().RunUntilIdle();
    FlushSession(browser());
  }

  // After SetUpThreeProfiles() in the run before: each tab is back in its
  // Space and profile, at its last page, with its history and its profile's
  // cookie.
  void CheckThreeProfiles() {
    ASSERT_TRUE(base::test::RunUntil([&] {
      return TabAt(browser(), CreditsUrl()) && TabAt(browser(), UrlsUrl()) &&
             TabAt(browser(), VersionUrl());
    }));
    Profile* work = real_profiles::GetLoadedProfile(kWorkDir);
    Profile* play = real_profiles::GetLoadedProfile(kPlayDir);
    ASSERT_TRUE(work);
    ASSERT_TRUE(play);

    struct Expect {
      GURL last;
      GURL back;
      raw_ptr<Profile> profile;
      std::u16string space;
      std::string cookie;
    };
    const Expect expects[] = {
        {CreditsUrl(), VersionUrl(), host(), u"Home", "home=1"},
        {UrlsUrl(), VersionUrl(), work, u"Office", "work=1"},
        {VersionUrl(), UrlsUrl(), play, u"Games", "play=1"},
    };
    for (const Expect& expect : expects) {
      SCOPED_TRACE(expect.space);
      content::WebContents* tab = TabAt(browser(), expect.last);
      ASSERT_TRUE(tab);
      EXPECT_EQ(expect.profile, ProfileOf(tab));
      // Its Space, with its profile.
      std::optional<KoanWorkspaceController::SpaceInfo> space =
          SpaceNamed(browser(), expect.space);
      ASSERT_TRUE(space);
      EXPECT_EQ(space->id, SpaceOf(tab));
      EXPECT_EQ(real_profiles::DirOf(expect.profile), space->profile);
      // Its history: the cookie page, then the two chrome:// pages.
      content::NavigationController& history = tab->GetController();
      ASSERT_EQ(3, history.GetEntryCount());
      EXPECT_EQ(2, history.GetLastCommittedEntryIndex());
      EXPECT_EQ(expect.back, history.GetEntryAtIndex(1)->GetURL());
      tabs()->ActivateTabAt(tabs()->GetIndexOfWebContents(tab));
      ASSERT_TRUE(content::WaitForLoadStop(tab));
      ASSERT_TRUE(history.CanGoBack());
      history.GoBack();
      ASSERT_TRUE(content::WaitForLoadStop(tab));
      EXPECT_EQ(expect.back, tab->GetLastCommittedURL());
      EXPECT_EQ(expect.profile, ProfileOf(tab));
      // Its profile's cookie only.
      const std::string cookies = CookiesSentBy(tab);
      EXPECT_EQ(expect.cookie, cookies);
    }
  }

 private:
  base::test::ScopedFeatureList features_;
};

}  // namespace

// A window with tabs of Default and two real profiles: after a restart each
// is back in its Space and profile, at its last page, with back/forward and
// its profile's cookie.
IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionBrowserTest,
                       PRE_RestartRestoresEachTabIntoItsProfile) {
  ASSERT_NO_FATAL_FAILURE(SetUpThreeProfiles());
  // The session has the profile at once (RecordTabProfile()).
  content::WebContents* work_tab = TabAt(browser(), UrlsUrl());
  ASSERT_TRUE(work_tab);
  EXPECT_EQ(kWorkDir, GetTabSessionData(work_tab, kTabProfileSessionKey));
  EXPECT_EQ("", GetTabSessionData(TabAt(browser(), CreditsUrl()),
                                  kTabProfileSessionKey));
  // Its per-tab commands go to the window's session.
  EXPECT_EQ(host(), SessionProfileOfTab(work_tab));
}

IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionBrowserTest,
                       RestartRestoresEachTabIntoItsProfile) {
  ASSERT_NO_FATAL_FAILURE(CheckThreeProfiles());
}

// The same after a crash: the restore that follows brings each tab back in
// its profile at its last page.
IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionBrowserTest,
                       PRE_CrashRestoresEachTabIntoItsProfile) {
  ASSERT_NO_FATAL_FAILURE(SetUpThreeProfiles());
  // As ExitTypeService leaves it after a crash (KoanCrashRestoreBrowserTest).
  ExitTypeService::GetInstanceForProfile(host())
      ->SetWaitingForUserToAckCrashForTest(true);
}

IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionBrowserTest,
                       CrashRestoresEachTabIntoItsProfile) {
  ASSERT_EQ(ExitType::kCrashed,
            ExitTypeService::GetLastSessionExitType(host()));
  ASSERT_NO_FATAL_FAILURE(CheckThreeProfiles());
}

// Recently Closed (Cmd+Shift+T) reopens a closed Work tab in Work, in its
// Space, with its history.
IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionBrowserTest,
                       RecentlyClosedReopensInItsProfile) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  const tab_groups::TabGroupId office = NewSpace(browser(), u"Office", dir);
  content::WebContents* tab = OpenTab(browser(), VersionUrl());
  ASSERT_TRUE(tab);
  Load(tab, UrlsUrl());
  ASSERT_EQ(work, ProfileOf(tab));
  TabRestoreServiceLoadWaiter waiter(
      TabRestoreServiceFactory::GetForProfile(host()));
  waiter.Wait();
  tabs()->CloseWebContentsAt(tabs()->GetIndexOfWebContents(tab),
                             TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !TabAt(browser(), UrlsUrl()); }));
  // In the host's list, with its profile.
  sessions::TabRestoreService* service =
      TabRestoreServiceFactory::GetForProfile(host());
  ASSERT_FALSE(service->entries().empty());
  EXPECT_FALSE(TabRestoreServiceFactory::GetForProfileIfExisting(work) &&
               !TabRestoreServiceFactory::GetForProfileIfExisting(work)
                    ->entries()
                    .empty());

  chrome::RestoreTab(browser());
  ASSERT_TRUE(
      base::test::RunUntil([&] { return TabAt(browser(), UrlsUrl()); }));
  content::WebContents* reopened = TabAt(browser(), UrlsUrl());
  EXPECT_EQ(work, ProfileOf(reopened));
  EXPECT_EQ(office, SpaceOf(reopened));
  EXPECT_EQ(2, reopened->GetController().GetEntryCount());
  ASSERT_TRUE(content::WaitForLoadStop(reopened));
  EXPECT_EQ(work, ProfileOf(reopened));
}

// A closed tab of a profile deleted since: the delete takes it out of
// Recently Closed (#759), on disk too, so the last session's list doesn't
// bring it back, in its profile or the host's.
IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionBrowserTest,
                       PRE_RecentlyClosedDropsADeletedProfilesTab) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  Profile* gone = Create(u"Gone", &dir);
  ASSERT_TRUE(gone);
  const tab_groups::TabGroupId temp = NewSpace(browser(), u"Temp", dir);
  content::WebContents* tab = OpenTab(browser(), CreditsUrl());
  ASSERT_TRUE(tab);
  ASSERT_EQ(gone, ProfileOf(tab));
  TabRestoreServiceLoadWaiter waiter(
      TabRestoreServiceFactory::GetForProfile(host()));
  waiter.Wait();
  tabs()->CloseWebContentsAt(tabs()->GetIndexOfWebContents(tab),
                             TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !TabAt(browser(), CreditsUrl()); }));
  sessions::TabRestoreService* service =
      TabRestoreServiceFactory::GetForProfile(host());
  ASSERT_TRUE(HasClosedTab(*service, CreditsUrl()));
  // Arc's rule (#759): its Space is Default's before it can go.
  GetSpaces(browser())->SetSpaceProfile(temp, std::string());
  base::test::TestFuture<void> deleted;
  ASSERT_TRUE(DeleteSpaceProfile(host(), dir, deleted.GetCallback()));
  ASSERT_TRUE(deleted.Wait());
  EXPECT_FALSE(HasClosedTab(*service, CreditsUrl()));
  FlushSession(browser());
}

IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionBrowserTest,
                       RecentlyClosedDropsADeletedProfilesTab) {
  // (The deleted profile was the first one made.)
  EXPECT_FALSE(real_profiles::FindProfile(kWorkDir));
  sessions::TabRestoreService* service =
      TabRestoreServiceFactory::GetForProfile(host());
  service->LoadTabsFromLastSession();
  TabRestoreServiceLoadWaiter waiter(service);
  waiter.Wait();
  EXPECT_FALSE(HasClosedTab(*service, CreditsUrl()));
  if (!service->entries().empty()) {
    chrome::RestoreTab(browser());
  }
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(TabAt(browser(), CreditsUrl()));
}

// The same for a session tab: one whose profile isn't there is created in
// the window's profile, never loads its page there, and closes.
IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionBrowserTest,
                       RestoredTabOfAGoneProfileIsDropped) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), VersionUrl()));
  const int count = tabs()->count();
  sessions::SerializedNavigationEntry navigation;
  navigation.set_index(0);
  navigation.set_virtual_url(CreditsUrl());
  navigation.set_original_request_url(CreditsUrl());
  navigation.set_transition_type(ui::PAGE_TRANSITION_AUTO_BOOKMARK);
  const sessions::SerializedNavigationEntry navigations[] = {navigation};
  content::WebContents* restored = chrome::AddRestoredTab(
      browser(), navigations, tabs()->count(), /*selected_navigation=*/0,
      /*extension_app_id=*/std::string(), /*group=*/std::nullopt,
      /*select=*/false, /*pin=*/false, base::TimeTicks(), base::Time(),
      /*storage_namespace=*/nullptr, sessions::SerializedUserAgentOverride(),
      {{kTabProfileSessionKey, "Profile 9"}},
      /*from_session_restore=*/true, /*is_active_browser=*/std::nullopt);
  ASSERT_TRUE(restored);
  EXPECT_EQ(host(), ProfileOf(restored));
  EXPECT_NE(CreditsUrl(), restored->GetVisibleURL());
  EXPECT_TRUE(base::test::RunUntil([&] { return tabs()->count() == count; }));
}

// Window sync: a pinned Work tab's placeholder in a second window is in
// Work, and after a restart both windows' copies are back in Work. (The page
// moving between windows is KoanRealProfileTabsBrowserTest's
// WindowSyncMovesAWorkPage.)
IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionBrowserTest,
                       PRE_WindowSyncKeepsAWorkTabInWork) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  NewSpace(browser(), u"Office", dir);
  content::WebContents* page = OpenTab(browser(), VersionUrl());
  ASSERT_TRUE(page);
  ASSERT_EQ(work, ProfileOf(page));
  GetPinnedTabs(browser())->PinInSpace(tabs()->GetActiveTab());

  BrowserWindowInterface* other = CreateBrowser(host());
  ASSERT_TRUE(WaitForSpaceCount(other, 2));
  std::string item;
  content::WebContents* placeholder = nullptr;
  TabStripModel* other_tabs = other->GetTabStripModel();
  ASSERT_TRUE(base::test::RunUntil([&] {
    item = GetTabSessionData(page, kItemIdSessionKey);
    for (int i = 0; !item.empty() && i < other_tabs->count(); ++i) {
      content::WebContents* each = other_tabs->GetWebContentsAt(i);
      if (GetTabSessionData(each, kItemIdSessionKey) == item) {
        placeholder = each;
        return true;
      }
    }
    return false;
  }));
  EXPECT_EQ(work, ProfileOf(placeholder));
  EXPECT_EQ(dir, GetTabSessionData(placeholder, kTabProfileSessionKey));

  // The page records its profile as well.
  EXPECT_EQ(dir, GetTabSessionData(page, kTabProfileSessionKey));
  base::RunLoop().RunUntilIdle();
  FlushSession(browser());
}

IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionBrowserTest,
                       WindowSyncKeepsAWorkTabInWork) {
  Profile* work = real_profiles::GetLoadedProfile(kWorkDir);
  ASSERT_TRUE(work);
  // Two windows again.
  BrowserWindowInterface* other = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
        [&](BrowserWindowInterface* each) {
          if (each != browser() && each->GetProfile() == host()) {
            other = each;
          }
          return true;
        });
    return other != nullptr;
  }));
  // Each has the synced tab (the page in one, its placeholder in the other),
  // and each copy is Work's.
  for (BrowserWindowInterface* window : {browser(), other}) {
    content::WebContents* synced = nullptr;
    const bool found = base::test::RunUntil([&] {
      TabStripModel* model = window->GetTabStripModel();
      for (int i = 0; i < model->count(); ++i) {
        content::WebContents* each = model->GetWebContentsAt(i);
        if (!GetTabSessionData(each, kItemIdSessionKey).empty()) {
          synced = each;
          return true;
        }
      }
      return false;
    });
    std::string tabs_seen;
    TabStripModel* model = window->GetTabStripModel();
    for (int i = 0; i < model->count(); ++i) {
      content::WebContents* each = model->GetWebContentsAt(i);
      tabs_seen += each->GetVisibleURL().spec() + " (" +
                   real_profiles::DirOf(ProfileOf(each)) + ") ";
    }
    ASSERT_TRUE(found) << tabs_seen;
    EXPECT_EQ(work, ProfileOf(synced)) << tabs_seen;
    EXPECT_EQ(kWorkDir, GetTabSessionData(synced, kTabProfileSessionKey));
  }
}

// --- A Space with only its empty tab survives restarts (#819) ---

namespace {

// The one container the user has, Serialize()d.
std::string SoleContainer(BrowserWindowInterface* browser) {
  const std::vector<containers::UserContainer> listed =
      containers::ParseUserContainers(
          browser->GetProfile()->GetPrefs()->GetList(prefs::kUserContainers));
  return listed.size() == 1 ? containers::Serialize(listed[0].id)
                            : std::string();
}

// The Space named `name` in `browser`, once it is there, holding only its
// empty tab, which is the window's profile's.
void ExpectOnlyEmptyTab(BrowserWindowInterface* browser,
                        const std::u16string& name,
                        const std::string& space_profile,
                        const std::string& space_container) {
  const auto find = [&]() -> std::optional<KoanWorkspaceController::SpaceInfo> {
    for (const auto& space : GetSpaces(browser)->GetSpaces()) {
      if (space.name == name) {
        return space;
      }
    }
    return std::nullopt;
  };
  ASSERT_TRUE(base::test::RunUntil([&] { return find().has_value(); }));
  const std::optional<KoanWorkspaceController::SpaceInfo> space = find();
  EXPECT_EQ(space_profile, space->profile);
  EXPECT_EQ(space_container, space->container);
  TabStripModel* model = browser->GetTabStripModel();
  const std::vector<int> indices = TabsOfSpace(model, space->id);
  ASSERT_EQ(1u, indices.size());
  EXPECT_TRUE(IsEmptyTab(model->GetTabAtIndex(indices[0])));
  EXPECT_EQ(browser->GetProfile(),
            ProfileOf(model->GetWebContentsAt(indices[0])));
}

}  // namespace

// A Space of a real profile made in Settings' way, holding only its empty
// tab: back after each of three starts.
IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionBrowserTest,
                       PRE_PRE_PRE_EmptySpaceSurvivesThreeStarts) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  ASSERT_TRUE(Create(u"Work", &dir));
  ASSERT_EQ(kWorkDir, dir);
  NewSpace(browser(), u"Office", dir);
  ASSERT_NO_FATAL_FAILURE(
      ExpectOnlyEmptyTab(browser(), u"Office", kWorkDir, std::string()));
  ASSERT_NO_FATAL_FAILURE(QuitLikeAUser(browser()));
}

IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionBrowserTest,
                       PRE_PRE_EmptySpaceSurvivesThreeStarts) {
  ASSERT_NO_FATAL_FAILURE(
      ExpectOnlyEmptyTab(browser(), u"Office", kWorkDir, std::string()));
  ASSERT_NO_FATAL_FAILURE(QuitLikeAUser(browser()));
}

IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionBrowserTest,
                       PRE_EmptySpaceSurvivesThreeStarts) {
  ASSERT_NO_FATAL_FAILURE(
      ExpectOnlyEmptyTab(browser(), u"Office", kWorkDir, std::string()));
  ASSERT_NO_FATAL_FAILURE(QuitLikeAUser(browser()));
}

IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionBrowserTest,
                       EmptySpaceSurvivesThreeStarts) {
  ASSERT_NO_FATAL_FAILURE(
      ExpectOnlyEmptyTab(browser(), u"Office", kWorkDir, std::string()));
}

// Off, nothing changes: a tab's session is its own profile's, no profile is
// recorded, and a restored tab is the window's whatever its data says.
class KoanRealProfileSessionOffBrowserTest : public InProcessBrowserTest {
 public:
  KoanRealProfileSessionOffBrowserTest() {
    features_.InitAndDisableFeature(features::kKoanRealProfiles);
  }

 private:
  base::test::ScopedFeatureList features_;
};

IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionOffBrowserTest, NothingChanges) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), VersionUrl()));
  content::WebContents* contents =
      browser()->GetTabStripModel()->GetActiveWebContents();
  Profile* profile = browser()->GetProfile();
  EXPECT_EQ(profile, SessionProfileOfTab(contents));
  RecordTabProfile(contents);
  EXPECT_EQ("", GetTabSessionData(contents, kTabProfileSessionKey));
  EXPECT_FALSE(GetTabSessionData(contents).contains(kTabProfileSessionKey));
  EXPECT_EQ(profile,
            ProfileOfRestoredTab(profile, {{kTabProfileSessionKey, kWorkDir}}));
}

// Off: a container's Space with only its empty tab is back after each of
// three starts too.
class KoanRealProfileSessionOffEmptySpaceBrowserTest
    : public KoanRealProfileSessionOffBrowserTest {
 public:
  void SetUpOnMainThread() override {
    KoanRealProfileSessionOffBrowserTest::SetUpOnMainThread();
    SessionStartupPref::SetStartupPref(
        browser()->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  }
};

IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionOffEmptySpaceBrowserTest,
                       PRE_PRE_PRE_EmptySpaceSurvivesThreeStarts) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::optional<containers::UserContainer> container;
  {
    ScopedListPrefUpdate update(browser()->GetProfile()->GetPrefs(),
                                prefs::kUserContainers);
    container = containers::AddUserContainer(update.Get(), u"Work");
  }
  ASSERT_TRUE(container);
  KoanWorkspaceController* spaces = GetSpaces(browser());
  spaces->CreateSpace(u"Office", u"", {}, containers::Serialize(container->id));
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  ASSERT_NO_FATAL_FAILURE(
      ExpectOnlyEmptyTab(browser(), u"Office", std::string(),
                         containers::Serialize(container->id)));
  ASSERT_NO_FATAL_FAILURE(QuitLikeAUser(browser()));
}

IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionOffEmptySpaceBrowserTest,
                       PRE_PRE_EmptySpaceSurvivesThreeStarts) {
  ASSERT_NO_FATAL_FAILURE(ExpectOnlyEmptyTab(
      browser(), u"Office", std::string(), SoleContainer(browser())));
  ASSERT_NO_FATAL_FAILURE(QuitLikeAUser(browser()));
}

IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionOffEmptySpaceBrowserTest,
                       PRE_EmptySpaceSurvivesThreeStarts) {
  ASSERT_NO_FATAL_FAILURE(ExpectOnlyEmptyTab(
      browser(), u"Office", std::string(), SoleContainer(browser())));
  ASSERT_NO_FATAL_FAILURE(QuitLikeAUser(browser()));
}

IN_PROC_BROWSER_TEST_F(KoanRealProfileSessionOffEmptySpaceBrowserTest,
                       EmptySpaceSurvivesThreeStarts) {
  ASSERT_NO_FATAL_FAILURE(ExpectOnlyEmptyTab(
      browser(), u"Office", std::string(), SoleContainer(browser())));
}

}  // namespace koan
