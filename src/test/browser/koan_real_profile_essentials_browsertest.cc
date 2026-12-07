// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// Essentials per real profile (#780, tracker #742, koan_essentials_profiles.h):
// with features::kKoanRealProfiles on, each real profile (Default included)
// has a grid of its own, the window shows the active Space's profile's,
// Essentials are WebContents of their profile (pinning and unpinning keep
// it, and so their logins), window sync keeps a synced Essential in its
// profile's grid, and an Essential comes back in its profile after a
// restart (#752), also from Chromium's pinned-tab list on a start that
// doesn't restore the session (#808; with window sync off, #811). Off, the
// grids are the containers' as before
// (koan_essentials_profiles_browsertest.cc).

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/memory/raw_ptr.h"
#include "base/path_service.h"
#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "base/values.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/pinned_tab_codec.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/tab_strip_region_view.h"
#include "chrome/common/chrome_constants.h"
#include "chrome/common/chrome_paths.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_essentials_profiles.h"
#include "koan/browser/ui/views/koan_pinned_tabs.h"
#include "koan/browser/ui/views/koan_session_data.h"
#include "koan/browser/ui/views/koan_space_profiles.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/cookies/canonical_cookie.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "services/network/public/mojom/cookie_manager.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/views/view.h"
#include "url/gurl.h"

namespace koan {

namespace {

Profile* ProfileOf(content::WebContents* contents) {
  return contents ? Profile::FromBrowserContext(contents->GetBrowserContext())
                  : nullptr;
}

// Every tab of `window`: pinned or not, its visible URL and its profile's
// folder, for a failure's message.
std::string TabsText(BrowserWindowInterface* window) {
  TabStripModel* model = window->GetTabStripModel();
  std::string text;
  for (int i = 0; i < model->count(); ++i) {
    content::WebContents* each = model->GetWebContentsAt(i);
    text += base::StrCat({model->IsTabPinned(i) ? "[pinned] " : "",
                          each->GetVisibleURL().spec(), " (",
                          real_profiles::DirOf(ProfileOf(each)), ")\n"});
  }
  return text;
}

// The window sync item id of a synced tab (koan_window_sync_items.cc).
constexpr char kItemIdSessionKey[] = "koan.window_sync.item";

class KoanRealProfileEssentialsBrowserTest : public InProcessBrowserTest {
 public:
  KoanRealProfileEssentialsBrowserTest() {
    features_.InitAndEnableFeature(features::kKoanRealProfiles);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
    SessionStartupPref::SetStartupPref(
        host(), SessionStartupPref(SessionStartupPref::LAST));
  }

 protected:
  Profile* host() { return browser()->GetProfile(); }
  TabStripModel* tabs() { return browser()->GetTabStripModel(); }
  KoanWorkspaceController* spaces() { return GetSpaces(browser()); }
  KoanPinnedTabController* pinned() { return GetPinnedTabs(browser()); }

  GURL Page(const std::string& path = "/title1.html") {
    return embedded_test_server()->GetURL(path);
  }

  // New Profile `name` (Settings), loaded, and a Space `space` with it (the
  // Create-a-Space form), shown. Returns the profile's folder.
  std::string AddProfileSpace(const std::u16string& name,
                              const std::u16string& space) {
    const std::optional<std::string> dir = CreateSpaceProfile(host(), name);
    if (!dir) {
      ADD_FAILURE() << "no profile";
      return std::string();
    }
    if (!base::test::RunUntil(
            [&] { return real_profiles::GetLoadedProfile(*dir) != nullptr; })) {
      ADD_FAILURE() << "profile didn't load";
    }
    const size_t count = spaces()->GetSpaces().size();
    spaces()->CreateSpace(space, u"", {}, std::string(), *dir);
    if (!WaitForSpaceCount(browser(), count + 1)) {
      ADD_FAILURE() << "no Space";
    }
    return *dir;
  }

  // The Space named `name` of `window`.
  std::optional<tab_groups::TabGroupId> SpaceNamed(
      BrowserWindowInterface* window,
      const std::u16string& name) {
    for (const auto& info : GetSpaces(window)->GetSpaces()) {
      if (info.name == name) {
        return info.id;
      }
    }
    return std::nullopt;
  }

  // Opens `url` in a new foreground tab of the active Space (Cmd+T and the
  // URL bar: in the Space's profile), loaded.
  tabs::TabInterface* OpenTab(const GURL& url,
                              BrowserWindowInterface* window = nullptr) {
    window = window ? window : browser();
    if (!ui_test_utils::NavigateToURLWithDisposition(
            window, url, WindowOpenDisposition::kNewForegroundTab,
            ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP)) {
      return nullptr;
    }
    return window->GetTabStripModel()->GetActiveTab();
  }

  // Opens `url` in the active Space and makes it an Essential (the menu's
  // Add to Essentials).
  tabs::TabInterface* OpenEssential(const GURL& url,
                                    BrowserWindowInterface* window = nullptr) {
    window = window ? window : browser();
    tabs::TabInterface* tab = OpenTab(url, window);
    if (!tab) {
      return nullptr;
    }
    GetPinnedTabs(window)->AddToEssentials(tab);
    return tab->IsPinned() ? tab : nullptr;
  }

  // Waits for the grid of `window` to show `shown`'s Essentials (a profile
  // folder; empty for Default).
  [[nodiscard]] bool WaitForGrid(const std::string& shown,
                                 BrowserWindowInterface* window = nullptr) {
    window = window ? window : browser();
    return base::test::RunUntil([&] {
      const containers::EssentialsProfiles& profiles =
          GetSpaces(window)->essentials_profiles();
      return profiles.separate && profiles.shown == shown;
    });
  }

  // Waits until the grid shows `tab`'s tile (`shown`) or hides it.
  [[nodiscard]] bool WaitForTile(tabs::TabInterface* tab, bool shown) {
    return base::test::RunUntil([&] {
      views::View* tile = BrowserView::GetBrowserViewForBrowser(browser())
                              ->tab_strip_view()
                              ->GetTabAnchorView(tab->GetHandle());
      return tile && tile->GetVisible() == shown;
    });
  }

  // The names and values of `profile`'s cookies.
  std::vector<std::string> Cookies(Profile* profile) {
    base::test::TestFuture<const std::vector<net::CanonicalCookie>&> cookies;
    profile->GetDefaultStoragePartition()
        ->GetCookieManagerForBrowserProcess()
        ->GetAllCookies(cookies.GetCallback());
    std::vector<std::string> list;
    for (const net::CanonicalCookie& cookie : cookies.Get()) {
      list.push_back(cookie.Name() + "=" + cookie.Value());
    }
    return list;
  }

 private:
  base::test::ScopedFeatureList features_;
};

}  // namespace

// Each real profile has its own grid, Default's included: an Essential pinned
// in a Space is its profile's WebContents and in its profile's grid, the
// window shows the active Space's profile's grid, Zen's 12 are counted per
// profile, and Spaces with the same profile share a grid.
IN_PROC_BROWSER_TEST_F(KoanRealProfileEssentialsBrowserTest,
                       EachProfileHasItsGrid) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  const tab_groups::TabGroupId home = spaces()->GetSpaces()[0].id;
  const std::string work_dir = AddProfileSpace(u"Work", u"Office");
  const tab_groups::TabGroupId office = *spaces()->GetActiveSpace();
  const std::string play_dir = AddProfileSpace(u"Play", u"Games");
  const tab_groups::TabGroupId games = *spaces()->GetActiveSpace();
  Profile* work = real_profiles::GetLoadedProfile(work_dir);
  Profile* play = real_profiles::GetLoadedProfile(play_dir);
  ASSERT_TRUE(work && play && work != play);

  spaces()->SwitchTo(home);
  ASSERT_TRUE(WaitForGrid(std::string()));
  tabs::TabInterface* news = OpenEssential(Page("/title1.html"));
  ASSERT_TRUE(news);
  EXPECT_EQ(host(), ProfileOf(news->GetContents()));
  EXPECT_EQ("", EssentialsProfileOf(news->GetContents()));

  spaces()->SwitchTo(office);
  ASSERT_TRUE(WaitForGrid(work_dir));
  tabs::TabInterface* mail = OpenEssential(Page("/title2.html"));
  ASSERT_TRUE(mail);
  EXPECT_EQ(work, ProfileOf(mail->GetContents()));
  EXPECT_EQ(work_dir, GetEssentialsGrid(mail));

  spaces()->SwitchTo(games);
  ASSERT_TRUE(WaitForGrid(play_dir));
  tabs::TabInterface* game = OpenEssential(Page("/title3.html"));
  ASSERT_TRUE(game);
  EXPECT_EQ(play, ProfileOf(game->GetContents()));
  EXPECT_EQ(play_dir, GetEssentialsGrid(game));

  // Zen's 12 are counted per grid.
  EXPECT_EQ(1, pinned()->EssentialsCountIn(std::string()));
  EXPECT_EQ(1, pinned()->EssentialsCountIn(work_dir));
  EXPECT_EQ(1, pinned()->EssentialsCountIn(play_dir));
  EXPECT_EQ(3, tabs()->IndexOfFirstNonPinnedTab());

  // Switching Spaces switches grids: each Space shows its profile's only.
  struct Expected {
    tab_groups::TabGroupId space;
    std::string grid;
    raw_ptr<tabs::TabInterface> shown;
  };
  for (const Expected& expected :
       {Expected{home, "", news}, Expected{office, work_dir, mail},
        Expected{games, play_dir, game}, Expected{home, "", news}}) {
    SCOPED_TRACE(expected.grid);
    spaces()->SwitchTo(expected.space);
    ASSERT_TRUE(WaitForGrid(expected.grid));
    EXPECT_EQ(1, pinned()->EssentialsCount());
    for (tabs::TabInterface* each : {news, mail, game}) {
      const bool shown = each == expected.shown;
      EXPECT_EQ(shown, IsEssentialShown(each));
      EXPECT_EQ(!shown, IsHiddenTab(each));
      EXPECT_TRUE(WaitForTile(each, shown));
    }
  }

  // A second Space of Work shares Work's grid.
  spaces()->CreateSpace(u"Office 2", u"", {}, std::string(), work_dir);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 4));
  ASSERT_TRUE(WaitForGrid(work_dir));
  EXPECT_TRUE(IsEssentialShown(mail));
  EXPECT_FALSE(IsEssentialShown(news));
  EXPECT_FALSE(IsEssentialShown(game));
}

// Pinning a tab of a profile puts that WebContents in its profile's grid,
// and unpinning leaves it a tab of the same profile (with its login); a tab
// of another profile than the grid shown can't join it (Zen's
// canEssentialBeAdded()), and a new Essential opened in a Space is its
// profile's.
IN_PROC_BROWSER_TEST_F(KoanRealProfileEssentialsBrowserTest,
                       PinAndUnpinKeepTheProfile) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  const tab_groups::TabGroupId home = spaces()->GetSpaces()[0].id;
  const std::string work_dir = AddProfileSpace(u"Work", u"Office");
  const tab_groups::TabGroupId office = *spaces()->GetActiveSpace();
  Profile* work = real_profiles::GetLoadedProfile(work_dir);
  ASSERT_TRUE(WaitForGrid(work_dir));

  tabs::TabInterface* tab = OpenTab(Page());
  ASSERT_TRUE(tab);
  content::WebContents* contents = tab->GetContents();
  ASSERT_EQ(work, ProfileOf(contents));
  ASSERT_TRUE(
      content::ExecJs(contents, "document.cookie = 'login=work; max-age=60'"));

  // Pinned: the same WebContents, Work's, in Work's grid, shown.
  EXPECT_TRUE(pinned()->CanAddToEssentials(tab));
  pinned()->AddToEssentials(tab);
  ASSERT_TRUE(tab->IsPinned());
  EXPECT_EQ(contents, tab->GetContents());
  EXPECT_EQ(work, ProfileOf(tab->GetContents()));
  EXPECT_EQ(work_dir, GetEssentialsGrid(tab));
  EXPECT_TRUE(IsEssentialShown(tab));
  EXPECT_EQ(1, pinned()->EssentialsCountIn(work_dir));
  EXPECT_EQ(0, pinned()->EssentialsCountIn(std::string()));

  // Unpinned: a normal tab of the Space, still Work's, still signed in.
  pinned()->RemoveFromEssentials(tab);
  ASSERT_FALSE(tab->IsPinned());
  EXPECT_EQ(office, tab->GetGroup());
  EXPECT_EQ(contents, tab->GetContents());
  EXPECT_EQ(work, ProfileOf(tab->GetContents()));
  EXPECT_EQ("login=work", content::EvalJs(contents, "document.cookie"));
  EXPECT_EQ(0, pinned()->EssentialsCountIn(work_dir));

  // While the Default Space is shown, a Work tab can't join Default's grid
  // (a Space's tab is in its Space's profile, #756: one moved to the Default
  // Space reopens as Default's).
  spaces()->SwitchTo(home);
  ASSERT_TRUE(WaitForGrid(std::string()));
  ASSERT_EQ(office, tab->GetGroup());
  ASSERT_EQ(work, ProfileOf(tab->GetContents()));
  EXPECT_EQ(work_dir, GetEssentialsGrid(tab));
  EXPECT_FALSE(pinned()->CanAddToEssentials(tab));
  tabs::TabInterface* own = OpenTab(Page("/title2.html"));
  ASSERT_TRUE(own);
  EXPECT_TRUE(pinned()->CanAddToEssentials(own));

  // A new Essential (a pinned tab Navigate() makes, as an extension's
  // chrome.tabs.create({pinned: true})) in Office is Work's, in Work's grid.
  spaces()->SwitchTo(office);
  ASSERT_TRUE(WaitForGrid(work_dir));
  NavigateParams params(browser(), Page("/title3.html"),
                        ui::PAGE_TRANSITION_TYPED);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  params.tabstrip_add_types |= AddTabTypes::ADD_PINNED;
  ui_test_utils::NavigateToURL(&params);
  ASSERT_TRUE(params.navigated_or_inserted_contents);
  tabs::TabInterface* opened = tabs::TabInterface::GetFromContents(
      params.navigated_or_inserted_contents);
  ASSERT_TRUE(opened->IsPinned());
  EXPECT_EQ(work, ProfileOf(opened->GetContents()));
  EXPECT_EQ(work_dir, GetEssentialsGrid(opened));
  EXPECT_TRUE(IsEssentialShown(opened));
}

// An Essential's cookies are its profile's: an Essential of the same site in
// Default and in Work each keep their own login, across a reload.
IN_PROC_BROWSER_TEST_F(KoanRealProfileEssentialsBrowserTest,
                       AnEssentialsCookieIsItsProfiles) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  const tab_groups::TabGroupId home = spaces()->GetSpaces()[0].id;
  const std::string work_dir = AddProfileSpace(u"Work", u"Office");
  const tab_groups::TabGroupId office = *spaces()->GetActiveSpace();
  Profile* work = real_profiles::GetLoadedProfile(work_dir);

  spaces()->SwitchTo(home);
  ASSERT_TRUE(WaitForGrid(std::string()));
  tabs::TabInterface* in_default = OpenEssential(Page());
  ASSERT_TRUE(in_default);
  ASSERT_TRUE(content::ExecJs(in_default->GetContents(),
                              "document.cookie = 'login=bob; max-age=60'"));

  spaces()->SwitchTo(office);
  ASSERT_TRUE(WaitForGrid(work_dir));
  tabs::TabInterface* in_work = OpenEssential(Page());
  ASSERT_TRUE(in_work);
  EXPECT_EQ("", content::EvalJs(in_work->GetContents(), "document.cookie"));
  ASSERT_TRUE(content::ExecJs(in_work->GetContents(),
                              "document.cookie = 'login=alice; max-age=60'"));

  EXPECT_EQ(std::vector<std::string>{"login=alice"}, Cookies(work));
  EXPECT_EQ(std::vector<std::string>{"login=bob"}, Cookies(host()));

  // Reloaded, each reads its own profile's.
  for (tabs::TabInterface* each : {in_default, in_work}) {
    each->GetContents()->GetController().Reload(content::ReloadType::NORMAL,
                                                /*check_for_repost=*/false);
    ASSERT_TRUE(content::WaitForLoadStop(each->GetContents()));
  }
  EXPECT_EQ("login=bob",
            content::EvalJs(in_default->GetContents(), "document.cookie"));
  EXPECT_EQ("login=alice",
            content::EvalJs(in_work->GetContents(), "document.cookie"));
}

// An Essential of another profile that becomes active (Switch to Tab, an
// extension, a restored selection) shows the first Space of its profile
// (Zen's switchTabIfNeeded()), with that profile's grid.
IN_PROC_BROWSER_TEST_F(KoanRealProfileEssentialsBrowserTest,
                       ActivatingAnEssentialShowsItsProfilesSpace) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  const tab_groups::TabGroupId home = spaces()->GetSpaces()[0].id;
  const std::string work_dir = AddProfileSpace(u"Work", u"Office");
  const tab_groups::TabGroupId office = *spaces()->GetActiveSpace();
  tabs::TabInterface* mail = OpenEssential(Page());
  ASSERT_TRUE(mail);

  spaces()->SwitchTo(home);
  ASSERT_TRUE(WaitForGrid(std::string()));
  ASSERT_FALSE(IsEssentialShown(mail));
  tabs()->ActivateTabAt(tabs()->GetIndexOfTab(mail));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return spaces()->GetActiveSpace() == office; }));
  ASSERT_TRUE(WaitForGrid(work_dir));
  EXPECT_EQ(mail, tabs()->GetActiveTab());
  EXPECT_TRUE(IsEssentialShown(mail));
}

// Window sync across two windows: a Work Essential pinned in one window is a
// Work placeholder in the other, in its Work grid (hidden in its Default
// Space, shown in its Office); when the window with the page closes, the page
// itself comes over, still Work's and in Work's grid.
IN_PROC_BROWSER_TEST_F(KoanRealProfileEssentialsBrowserTest,
                       WindowSyncKeepsAnEssentialInItsProfilesGrid) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  const tab_groups::TabGroupId home = spaces()->GetSpaces()[0].id;
  const std::string work_dir = AddProfileSpace(u"Work", u"Office");
  const tab_groups::TabGroupId office = *spaces()->GetActiveSpace();
  Profile* work = real_profiles::GetLoadedProfile(work_dir);

  BrowserWindowInterface* other = CreateBrowser(host());
  ASSERT_TRUE(WaitForSpaceCount(other, 2));
  const std::optional<tab_groups::TabGroupId> other_office =
      SpaceNamed(other, u"Office");
  ASSERT_TRUE(other_office);
  GetSpaces(other)->SwitchTo(*other_office);
  ASSERT_TRUE(WaitForGrid(work_dir, other));
  tabs::TabInterface* mail = OpenEssential(Page(), other);
  ASSERT_TRUE(mail);
  content::WebContents* page = mail->GetContents();
  ASSERT_EQ(work, ProfileOf(page));

  // This window's placeholder for it: an Essential of Work, in Work's grid.
  tabs::TabInterface* placeholder = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    const std::string item = GetTabSessionData(page, kItemIdSessionKey);
    for (int i = 0; !item.empty() && i < tabs()->count(); ++i) {
      content::WebContents* each = tabs()->GetWebContentsAt(i);
      if (each != page && GetTabSessionData(each, kItemIdSessionKey) == item) {
        placeholder = tabs()->GetTabAtIndex(i);
        return true;
      }
    }
    return false;
  }));
  EXPECT_TRUE(placeholder->IsPinned());
  EXPECT_EQ(work, ProfileOf(placeholder->GetContents()));
  spaces()->SwitchTo(home);
  ASSERT_TRUE(WaitForGrid(std::string()));
  EXPECT_FALSE(IsEssentialShown(placeholder));
  spaces()->SwitchTo(office);
  ASSERT_TRUE(WaitForGrid(work_dir));
  EXPECT_EQ(work_dir, GetEssentialsGrid(placeholder));
  EXPECT_TRUE(IsEssentialShown(placeholder));

  // The window with the page closes: the page moves here, in Work's grid.
  CloseBrowserSynchronously(other);
  const int index = tabs()->GetIndexOfWebContents(page);
  ASSERT_NE(TabStripModel::kNoTab, index);
  tabs::TabInterface* moved = tabs()->GetTabAtIndex(index);
  EXPECT_TRUE(moved->IsPinned());
  EXPECT_EQ(work, ProfileOf(page));
  EXPECT_EQ(Page(), page->GetLastCommittedURL());
  EXPECT_EQ(work_dir, GetEssentialsGrid(moved));
  EXPECT_TRUE(IsEssentialShown(moved));
}

// After a restart each Essential is back in its profile (#752 restores a
// real profile's tab from its koan.tab_profile), and so in its grid.
IN_PROC_BROWSER_TEST_F(KoanRealProfileEssentialsBrowserTest,
                       PRE_EssentialsComeBackInTheirProfile) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  const tab_groups::TabGroupId home = spaces()->GetSpaces()[0].id;
  AddProfileSpace(u"Work", u"Office");
  ASSERT_TRUE(OpenEssential(Page("/title2.html")));
  spaces()->SwitchTo(home);
  ASSERT_TRUE(WaitForGrid(std::string()));
  ASSERT_TRUE(OpenEssential(Page("/title1.html")));
  for (int i = 0; i < tabs()->count(); ++i) {
    EXPECT_TRUE(content::WaitForLoadStop(tabs()->GetWebContentsAt(i)));
  }
  FlushSession(browser());
}

IN_PROC_BROWSER_TEST_F(KoanRealProfileEssentialsBrowserTest,
                       EssentialsComeBackInTheirProfile) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  const std::optional<tab_groups::TabGroupId> home =
      spaces()->GetSpaces()[0].id;
  const std::optional<tab_groups::TabGroupId> office =
      SpaceNamed(browser(), u"Office");
  ASSERT_TRUE(office);
  const std::string work_dir = spaces()->GetSpaceProfile(*office);
  ASSERT_FALSE(work_dir.empty());
  ASSERT_EQ("", spaces()->GetSpaceProfile(*home));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return tabs()->IndexOfFirstNonPinnedTab() == 2; }));
  tabs::TabInterface* news = nullptr;
  tabs::TabInterface* mail = nullptr;
  // By path: the test server's port is another one after the restart.
  for (int i = 0; i < 2; ++i) {
    tabs::TabInterface* each = tabs()->GetTabAtIndex(i);
    (CurrentTabUrl(each->GetContents()).path() == "/title2.html" ? mail
                                                                 : news) = each;
  }
  ASSERT_TRUE(news && mail) << CurrentTabUrl(tabs()->GetWebContentsAt(0)) << " "
                            << CurrentTabUrl(tabs()->GetWebContentsAt(1));
  EXPECT_EQ(host(), ProfileOf(news->GetContents()));
  EXPECT_EQ(real_profiles::GetLoadedProfile(work_dir),
            ProfileOf(mail->GetContents()));

  spaces()->SwitchTo(*home);
  ASSERT_TRUE(WaitForGrid(std::string()));
  EXPECT_TRUE(IsEssentialShown(news));
  EXPECT_FALSE(IsEssentialShown(mail));
  spaces()->SwitchTo(*office);
  ASSERT_TRUE(WaitForGrid(work_dir));
  EXPECT_TRUE(IsEssentialShown(mail));
  EXPECT_FALSE(IsEssentialShown(news));
}

// A start that doesn't restore the session (On startup: the New Tab page)
// opens Chromium's pinned-tab list (PinnedTabCodec, #808): each Essential
// stored there comes back in its profile, with its logins, and in its grid,
// whichever Space was shown when Koan quit (Work's here). Only with window
// sync off: on, window sync brings the Essentials back instead (#811,
// koan_window_sync_startup_browsertest.cc).
IN_PROC_BROWSER_TEST_F(KoanRealProfileEssentialsBrowserTest,
                       PRE_PinnedListEssentialsOpenInTheirProfile) {
  host()->GetPrefs()->SetBoolean(prefs::kWindowSyncEnabled, false);
  SessionStartupPref::SetStartupPref(
      host(), SessionStartupPref(SessionStartupPref::DEFAULT));
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  const tab_groups::TabGroupId home = spaces()->GetSpaces()[0].id;
  const std::string work_dir = AddProfileSpace(u"Work", u"Office");
  const tab_groups::TabGroupId office = *spaces()->GetActiveSpace();
  Profile* work = real_profiles::GetLoadedProfile(work_dir);
  tabs::TabInterface* mail = OpenEssential(Page("/title2.html"));
  ASSERT_TRUE(mail);
  ASSERT_EQ(work, ProfileOf(mail->GetContents()));
  ASSERT_TRUE(content::ExecJs(mail->GetContents(),
                              "document.cookie = 'login=alice; max-age=3600'"));
  spaces()->SwitchTo(home);
  ASSERT_TRUE(WaitForGrid(std::string()));
  tabs::TabInterface* news = OpenEssential(Page("/title1.html"));
  ASSERT_TRUE(news);
  ASSERT_EQ(host(), ProfileOf(news->GetContents()));
  ASSERT_TRUE(content::ExecJs(news->GetContents(),
                              "document.cookie = 'login=bob; max-age=3600'"));
  // Quit with Work's Space shown.
  spaces()->SwitchTo(office);
  ASSERT_TRUE(WaitForGrid(work_dir));
  ASSERT_TRUE(base::test::RunUntil([&] {
    const base::ListValue& list =
        host()->GetPrefs()->GetList(prefs::kWorkspaceList);
    return list.size() == 2u;
  }));

  // The list Chromium opens at the next start: Work's Essential with its
  // profile, Default's as upstream stores it.
  PinnedTabCodec::WritePinnedTabs(host());
  const base::ListValue& stored =
      host()->GetPrefs()->GetList(::prefs::kPinnedTabs);
  ASSERT_EQ(2u, stored.size());
  for (const base::Value& entry : stored) {
    const base::DictValue& dict = entry.GetDict();
    const std::string* url = dict.FindString("url");
    ASSERT_TRUE(url);
    const std::string* dir = dict.FindString(kTabProfileSessionKey);
    if (GURL(*url).path() == "/title2.html") {
      ASSERT_TRUE(dir);
      EXPECT_EQ(work_dir, *dir);
    } else {
      EXPECT_FALSE(dir) << *dir;
    }
  }
  for (Profile* each : {host(), work}) {
    base::test::TestFuture<void> flushed;
    each->GetDefaultStoragePartition()
        ->GetCookieManagerForBrowserProcess()
        ->FlushCookieStore(flushed.GetCallback());
    ASSERT_TRUE(flushed.Wait());
  }
}

IN_PROC_BROWSER_TEST_F(KoanRealProfileEssentialsBrowserTest,
                       PinnedListEssentialsOpenInTheirProfile) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  const tab_groups::TabGroupId home = spaces()->GetSpaces()[0].id;
  const std::optional<tab_groups::TabGroupId> office =
      SpaceNamed(browser(), u"Office");
  ASSERT_TRUE(office);
  const std::string work_dir = spaces()->GetSpaceProfile(*office);
  ASSERT_FALSE(work_dir.empty());
  Profile* work = real_profiles::GetLoadedProfile(work_dir);
  ASSERT_TRUE(work);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return tabs()->IndexOfFirstNonPinnedTab() == 2; }));
  tabs::TabInterface* news = nullptr;
  tabs::TabInterface* mail = nullptr;
  // By path: the test server's port is another one after the restart, so
  // the pages at the old one may not have committed yet (the visible URL).
  for (int i = 0; i < 2; ++i) {
    tabs::TabInterface* each = tabs()->GetTabAtIndex(i);
    (each->GetContents()->GetVisibleURL().path() == "/title2.html" ? mail
                                                                   : news) =
        each;
  }
  ASSERT_TRUE(news && mail) << TabsText(browser());
  EXPECT_EQ(host(), ProfileOf(news->GetContents()));
  EXPECT_EQ(work, ProfileOf(mail->GetContents()));
  EXPECT_EQ("", EssentialsProfileOf(news->GetContents()));
  EXPECT_EQ(work_dir, GetEssentialsGrid(mail));
  // Essentials, in no Space, and no Space was made for Work's.
  EXPECT_FALSE(news->GetGroup());
  EXPECT_FALSE(mail->GetGroup());

  // Each with its profile's login.
  EXPECT_EQ(std::vector<std::string>{"login=alice"}, Cookies(work));
  EXPECT_EQ(std::vector<std::string>{"login=bob"}, Cookies(host()));
  ASSERT_TRUE(
      content::NavigateToURL(mail->GetContents(), Page("/title2.html")));
  ASSERT_TRUE(
      content::NavigateToURL(news->GetContents(), Page("/title1.html")));
  EXPECT_EQ("login=alice",
            content::EvalJs(mail->GetContents(), "document.cookie"));
  EXPECT_EQ("login=bob",
            content::EvalJs(news->GetContents(), "document.cookie"));

  // Each in its grid.
  spaces()->SwitchTo(home);
  ASSERT_TRUE(WaitForGrid(std::string()));
  EXPECT_TRUE(IsEssentialShown(news));
  EXPECT_FALSE(IsEssentialShown(mail));
  spaces()->SwitchTo(*office);
  ASSERT_TRUE(WaitForGrid(work_dir));
  EXPECT_TRUE(IsEssentialShown(mail));
  EXPECT_FALSE(IsEssentialShown(news));
  EXPECT_EQ(2u, spaces()->GetSpaces().size());
}

// A deleted profile's Essentials in Chromium's pinned-tab list (#759 with
// #808): the PRE_ step stores Work's Essential and Default's in the list,
// then deletes Work (Arc's rule: its Space moves to Default first). The next
// start opens Default's only, also when the list still has Work's (as a
// crash before the list is written again would leave it), and Work stays
// gone. With window sync off, as Chromium's list opens only then (#811).
class KoanRealProfileEssentialsDeleteBrowserTest
    : public KoanRealProfileEssentialsBrowserTest {
 protected:
  static constexpr char kDeletedMarker[] = "koan-test-deleted-profile";
  static constexpr char kStale[] = "http://127.0.0.1:9/stale";

  // Before the main step: Work's entry back in the list, whatever the PRE_
  // step's quit wrote there.
  bool SetUpUserDataDirectory() override {
    base::FilePath user_data;
    if (!base::PathService::Get(chrome::DIR_USER_DATA, &user_data)) {
      return false;
    }
    std::string dir;
    if (!base::ReadFileToString(user_data.AppendASCII(kDeletedMarker), &dir)) {
      // The PRE_ step.
      return true;
    }
    const base::FilePath file = user_data.AppendASCII(chrome::kInitialProfile)
                                    .Append(chrome::kPreferencesFilename);
    std::string text;
    if (!base::ReadFileToString(file, &text)) {
      return false;
    }
    std::optional<base::Value> prefs =
        base::JSONReader::Read(text, base::JSON_PARSE_CHROMIUM_EXTENSIONS);
    if (!prefs || !prefs->is_dict()) {
      return false;
    }
    base::ListValue pinned;
    if (const base::ListValue* stored =
            prefs->GetDict().FindList(::prefs::kPinnedTabs)) {
      pinned = stored->Clone();
    }
    pinned.Append(
        base::DictValue().Set("url", kStale).Set(kTabProfileSessionKey, dir));
    prefs->GetDict().Set(::prefs::kPinnedTabs, std::move(pinned));
    const std::optional<std::string> json = base::WriteJson(*prefs);
    return json && base::WriteFile(file, *json);
  }
};

IN_PROC_BROWSER_TEST_F(KoanRealProfileEssentialsDeleteBrowserTest,
                       PRE_PinnedListLeavesOutADeletedProfile) {
  host()->GetPrefs()->SetBoolean(prefs::kWindowSyncEnabled, false);
  SessionStartupPref::SetStartupPref(
      host(), SessionStartupPref(SessionStartupPref::DEFAULT));
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  const tab_groups::TabGroupId home = spaces()->GetSpaces()[0].id;
  const std::string work_dir = AddProfileSpace(u"Work", u"Office");
  ASSERT_FALSE(work_dir.empty());
  const tab_groups::TabGroupId office = *spaces()->GetActiveSpace();
  Profile* work = real_profiles::GetLoadedProfile(work_dir);
  tabs::TabInterface* mail = OpenEssential(Page("/title2.html"));
  ASSERT_TRUE(mail);
  ASSERT_EQ(work, ProfileOf(mail->GetContents()));
  spaces()->SwitchTo(home);
  ASSERT_TRUE(WaitForGrid(std::string()));
  tabs::TabInterface* news = OpenEssential(Page("/title1.html"));
  ASSERT_TRUE(news);
  ASSERT_EQ(host(), ProfileOf(news->GetContents()));
  PinnedTabCodec::WritePinnedTabs(host());
  ASSERT_EQ(2u, host()->GetPrefs()->GetList(::prefs::kPinnedTabs).size());

  spaces()->SetSpaceProfile(office, std::string());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return spaces()->GetSpaceProfile(office).empty(); }));
  const base::FilePath path = real_profiles::PathOf(work_dir);
  base::test::TestFuture<void> deleted;
  ASSERT_TRUE(DeleteSpaceProfile(host(), work_dir, deleted.GetCallback()));
  work = nullptr;
  mail = nullptr;
  ASSERT_TRUE(deleted.Wait());
  ASSERT_EQ(nullptr, real_profiles::GetLoadedProfile(work_dir));
  // Its Essential closed with it; Default's stays.
  ASSERT_EQ(1, tabs()->IndexOfFirstNonPinnedTab()) << TabsText(browser());
  // The list as a write now leaves it.
  PinnedTabCodec::WritePinnedTabs(host());
  ASSERT_EQ(1u, host()->GetPrefs()->GetList(::prefs::kPinnedTabs).size());
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    base::FilePath user_data;
    ASSERT_TRUE(base::PathService::Get(chrome::DIR_USER_DATA, &user_data));
    ASSERT_TRUE(
        base::WriteFile(user_data.AppendASCII(kDeletedMarker), work_dir));
  }
  ASSERT_TRUE(base::test::RunUntil([&] {
    base::ScopedAllowBlockingForTesting allow_blocking;
    return !base::DirectoryExists(path);
  }));
}

IN_PROC_BROWSER_TEST_F(KoanRealProfileEssentialsDeleteBrowserTest,
                       PinnedListLeavesOutADeletedProfile) {
  std::string work_dir;
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    base::FilePath user_data;
    ASSERT_TRUE(base::PathService::Get(chrome::DIR_USER_DATA, &user_data));
    ASSERT_TRUE(base::ReadFileToString(user_data.AppendASCII(kDeletedMarker),
                                       &work_dir));
  }
  ASSERT_FALSE(work_dir.empty());
  // Only Default's Essential, in Default.
  ASSERT_TRUE(base::test::RunUntil([&] {
    return tabs()->IndexOfFirstNonPinnedTab() >= 1;
  })) << TabsText(browser());
  // The start opened every tab it would before the test body; a left-out
  // entry would be there by now.
  base::RunLoop().RunUntilIdle();
  ASSERT_EQ(1, tabs()->IndexOfFirstNonPinnedTab()) << TabsText(browser());
  content::WebContents* news = tabs()->GetWebContentsAt(0);
  EXPECT_EQ("/title1.html", news->GetVisibleURL().path())
      << TabsText(browser());
  EXPECT_EQ(host(), ProfileOf(news));
  for (int i = 0; i < tabs()->count(); ++i) {
    EXPECT_EQ(host(), ProfileOf(tabs()->GetWebContentsAt(i)))
        << TabsText(browser());
    EXPECT_NE(GURL(kStale), tabs()->GetWebContentsAt(i)->GetVisibleURL());
  }
  // Work isn't loaded or listed again.
  EXPECT_EQ(nullptr, real_profiles::GetLoadedProfile(work_dir));
  for (const SpaceProfileInfo& info : GetSpaceProfiles(host())) {
    EXPECT_NE(work_dir, info.id);
  }
}

// Chromium's pinned-tab list in Preferences before the start: the PRE_ step
// runs the profile once (On startup: the New Tab page), then the list is
// written into its Preferences for the next start, which opens it. An
// Essential of the Koan profile "Profile 7", which isn't there, and one of
// Default's. (Unreachable pages: only the URLs matter.)
class KoanPinnedListBrowserTest : public InProcessBrowserTest {
 protected:
  static constexpr char kGone[] = "http://127.0.0.1:9/gone";
  static constexpr char kOwn[] = "http://127.0.0.1:9/own";

  bool SetUpUserDataDirectory() override {
    base::FilePath user_data;
    if (!base::PathService::Get(chrome::DIR_USER_DATA, &user_data)) {
      return false;
    }
    const base::FilePath file = user_data.AppendASCII(chrome::kInitialProfile)
                                    .Append(chrome::kPreferencesFilename);
    std::string text;
    if (!base::ReadFileToString(file, &text)) {
      // The PRE_ step: a new profile.
      return true;
    }
    std::optional<base::Value> prefs =
        base::JSONReader::Read(text, base::JSON_PARSE_CHROMIUM_EXTENSIONS);
    if (!prefs || !prefs->is_dict()) {
      return false;
    }
    base::ListValue pinned;
    pinned.Append(base::DictValue()
                      .Set("url", kGone)
                      .Set(kTabProfileSessionKey, "Profile 7"));
    pinned.Append(base::DictValue().Set("url", kOwn));
    prefs->GetDict().Set(::prefs::kPinnedTabs, std::move(pinned));
    const std::optional<std::string> json = base::WriteJson(*prefs);
    return json && base::WriteFile(file, *json);
  }

  // The PRE_ step: a start on the New Tab page from now on.
  void UseNewTabPageStart() {
    SessionStartupPref::SetStartupPref(
        browser()->GetProfile(),
        SessionStartupPref(SessionStartupPref::DEFAULT));
  }

  // The pinned tabs' URLs and profiles, in order.
  std::vector<std::pair<std::string, Profile*>> Pinned() {
    TabStripModel* model = browser()->GetTabStripModel();
    std::vector<std::pair<std::string, Profile*>> pinned;
    for (int i = 0; i < model->IndexOfFirstNonPinnedTab(); ++i) {
      content::WebContents* each = model->GetWebContentsAt(i);
      pinned.emplace_back(each->GetVisibleURL().spec(), ProfileOf(each));
    }
    return pinned;
  }

  // Waits for `count` pinned tabs.
  [[nodiscard]] bool WaitForPinned(size_t count) {
    return base::test::RunUntil([&] { return Pinned().size() == count; });
  }
};

class KoanPinnedListRealBrowserTest : public KoanPinnedListBrowserTest {
 public:
  KoanPinnedListRealBrowserTest() {
    features_.InitAndEnableFeature(features::kKoanRealProfiles);
  }

 private:
  base::test::ScopedFeatureList features_;
};

// With real profiles: an Essential whose profile is gone is left out, not
// opened in Default (as #752 drops such a restored tab).
IN_PROC_BROWSER_TEST_F(KoanPinnedListRealBrowserTest,
                       PRE_AnEssentialOfAGoneProfileIsLeftOut) {
  UseNewTabPageStart();
}

IN_PROC_BROWSER_TEST_F(KoanPinnedListRealBrowserTest,
                       AnEssentialOfAGoneProfileIsLeftOut) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  const std::vector<std::pair<std::string, Profile*>> expected = {
      {kOwn, browser()->GetProfile()}};
  ASSERT_TRUE(WaitForPinned(expected.size())) << TabsText(browser());
  EXPECT_EQ(expected, Pinned()) << TabsText(browser());
}

class KoanPinnedListOffBrowserTest : public KoanPinnedListBrowserTest {
 public:
  KoanPinnedListOffBrowserTest() {
    features_.InitAndDisableFeature(features::kKoanRealProfiles);
  }

 private:
  base::test::ScopedFeatureList features_;
};

// Off: a stored profile means nothing, and every entry opens in the window's
// profile, as before.
IN_PROC_BROWSER_TEST_F(KoanPinnedListOffBrowserTest,
                       PRE_EveryEssentialOpensInTheWindowsProfile) {
  UseNewTabPageStart();
}

IN_PROC_BROWSER_TEST_F(KoanPinnedListOffBrowserTest,
                       EveryEssentialOpensInTheWindowsProfile) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  const std::vector<std::pair<std::string, Profile*>> expected = {
      {kGone, browser()->GetProfile()}, {kOwn, browser()->GetProfile()}};
  ASSERT_TRUE(WaitForPinned(expected.size())) << TabsText(browser());
  EXPECT_EQ(expected, Pinned()) << TabsText(browser());
}

// Off: the grids are the containers', and a real profile's folder means
// nothing to them.
class KoanRealProfileEssentialsOffBrowserTest : public InProcessBrowserTest {
 public:
  KoanRealProfileEssentialsOffBrowserTest() {
    features_.InitAndDisableFeature(features::kKoanRealProfiles);
  }

 private:
  base::test::ScopedFeatureList features_;
};

IN_PROC_BROWSER_TEST_F(KoanRealProfileEssentialsOffBrowserTest,
                       GridsAreTheContainers) {
  EXPECT_EQ("", EssentialsProfileKey(std::string(), "Profile 1"));
  EXPECT_EQ("user:swork", EssentialsProfileKey("user:swork", "Profile 1"));
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  EXPECT_EQ("", EssentialsProfileOf(
                    browser()->GetTabStripModel()->GetActiveWebContents()));
}

}  // namespace koan
