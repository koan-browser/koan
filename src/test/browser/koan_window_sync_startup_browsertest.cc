// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// Essentials after a restart (#811): window sync brings them back, so a
// start that doesn't restore the session (On startup: the New Tab page)
// doesn't also open Chromium's pinned-tab list (PinnedTabCodec,
// koan::WindowSyncRestoresEssentials()), which would show each one twice.
// With real profiles off and on; a restore start is unchanged.

#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/location.h"
#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/pinned_tab_codec.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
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
#include "koan/browser/ui/views/koan_window_sync.h"
#include "koan/browser/ui/views/koan_window_sync_client.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/cookies/canonical_cookie.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "services/network/public/mojom/cookie_manager.mojom.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace koan {

namespace {

// The window sync item id of a synced tab (koan_window_sync_items.cc).
constexpr char kItemIdSessionKey[] = "koan.window_sync.item";

Profile* ProfileOf(content::WebContents* contents) {
  return contents ? Profile::FromBrowserContext(contents->GetBrowserContext())
                  : nullptr;
}

class KoanWindowSyncStartupBrowserTest : public InProcessBrowserTest {
 public:
  explicit KoanWindowSyncStartupBrowserTest(bool real_profiles) {
    features_.InitWithFeatureState(features::kKoanRealProfiles, real_profiles);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
  }

 protected:
  Profile* host() { return browser()->GetProfile(); }
  TabStripModel* tabs() { return browser()->GetTabStripModel(); }
  KoanWorkspaceController* spaces() { return GetSpaces(browser()); }
  KoanWindowSync* sync() { return KoanWindowSync::ForProfile(host()); }

  GURL Page(const std::string& path = "/title1.html") {
    return embedded_test_server()->GetURL(path);
  }

  // The next start: `type` (the New Tab page, or the last session).
  void SetStartup(SessionStartupPref::Type type) {
    SessionStartupPref::SetStartupPref(host(), SessionStartupPref(type));
  }

  // Opens `url` in the active Space and makes it an Essential (the menu's
  // Add to Essentials), with `cookie` set by its page.
  tabs::TabInterface* OpenEssential(const GURL& url,
                                    const std::string& cookie) {
    if (!ui_test_utils::NavigateToURLWithDisposition(
            browser(), url, WindowOpenDisposition::kNewForegroundTab,
            ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP)) {
      return nullptr;
    }
    tabs::TabInterface* tab = tabs()->GetActiveTab();
    if (!content::ExecJs(
            tab->GetContents(),
            base::StrCat({"document.cookie = '", cookie, "; max-age=3600'"}))) {
      return nullptr;
    }
    GetPinnedTabs(browser())->AddToEssentials(tab);
    return tab->IsPinned() ? tab : nullptr;
  }

  // The window sync model's Essentials.
  size_t SyncedEssentials() {
    size_t count = 0;
    for (const window_sync::ItemRecord& item : sync()->model().items()) {
      count += item.kind == window_sync::ItemRecord::Kind::kEssential;
    }
    return count;
  }

  // The window's Essentials (Chromium's pinned tabs).
  std::vector<tabs::TabInterface*> Essentials() {
    std::vector<tabs::TabInterface*> list;
    for (int i = 0; i < tabs()->IndexOfFirstNonPinnedTab(); ++i) {
      list.push_back(tabs()->GetTabAtIndex(i));
    }
    return list;
  }

  // Every tab of the window: pinned or not, its pinned and visible URLs and
  // its profile's folder, for a failure's message.
  std::string TabsText() {
    std::string text;
    for (int i = 0; i < tabs()->count(); ++i) {
      content::WebContents* each = tabs()->GetWebContentsAt(i);
      const KoanTabState* state = GetTabState(each);
      text += base::StrCat({tabs()->IsTabPinned(i) ? "[pinned] " : "",
                            state ? state->pinned_url.spec() : std::string(),
                            " ", each->GetVisibleURL().spec(), " (",
                            real_profiles::DirOf(ProfileOf(each)), ")",
                            IsWindowSyncPlaceholder(each) ? " placeholder" : "",
                            "\n"});
    }
    return text;
  }

  // The PRE_ step's end: the state window sync stores, and the pinned-tab
  // list Chromium would open at a start on the New Tab page, hold
  // `essentials` Essentials each; the cookies are on disk.
  void StoreForRestart(size_t essentials) {
    ASSERT_TRUE(base::test::RunUntil([&] {
      return SyncedEssentials() == essentials;
    })) << TabsText();
    PinnedTabCodec::WritePinnedTabs(host());
    ASSERT_EQ(essentials,
              host()->GetPrefs()->GetList(::prefs::kPinnedTabs).size());
    std::set<Profile*> profiles;
    for (tabs::TabInterface* tab : Essentials()) {
      profiles.insert(ProfileOf(tab->GetContents()));
    }
    for (Profile* each : profiles) {
      base::test::TestFuture<void> flushed;
      each->GetDefaultStoragePartition()
          ->GetCookieManagerForBrowserProcess()
          ->FlushCookieStore(flushed.GetCallback());
      ASSERT_TRUE(flushed.Wait());
    }
  }

  // Waits until window sync has brought the window in line with its state
  // and every Essential is one of its items, then past the window's next
  // report (KoanWindowSyncClient's kItemsReportDelay, 500 ms): a tab the
  // pinned-tab list had opened would be an item of its own by then.
  void WaitForSettledSync() {
    KoanWindowSyncClient* client = KoanWindowSyncClient::ForBrowser(browser());
    ASSERT_TRUE(client);
    ASSERT_TRUE(base::test::RunUntil([&] {
      if (!client->sync() || !client->sync()->IsInSync(client)) {
        return false;
      }
      for (tabs::TabInterface* tab : Essentials()) {
        if (GetTabSessionData(tab->GetContents(), kItemIdSessionKey).empty()) {
          return false;
        }
      }
      return true;
    })) << TabsText();
    base::RunLoop loop;
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, loop.QuitClosure(), base::Milliseconds(1500));
    loop.Run();
  }

  // Shows `tab`, a placeholder no window has the page of: it loads its
  // pinned URL (Zen's TabSelect; the test server's port of the PRE_ step,
  // which is gone, so an error page), then goes to `url` (the port now).
  [[nodiscard]] bool ShowAndLoad(tabs::TabInterface* tab, const GURL& url) {
    content::WebContents* contents = tab->GetContents();
    if (!IsWindowSyncPlaceholder(contents)) {
      ADD_FAILURE() << "not a placeholder\n" << TabsText();
      return false;
    }
    const GURL pinned = GetTabState(tab)->pinned_url;
    KoanWindowSyncClient* client = KoanWindowSyncClient::ForBrowser(browser());
    client->sync()->RequestShow(client,
                                GetTabSessionData(contents, kItemIdSessionKey));
    if (!base::test::RunUntil([&] {
          return !IsWindowSyncPlaceholder(tab->GetContents()) &&
                 tab->GetContents()->GetLastCommittedURL() == pinned;
        })) {
      ADD_FAILURE() << "the pinned URL didn't load\n" << TabsText();
      return false;
    }
    return content::NavigateToURL(tab->GetContents(), url);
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

class KoanWindowSyncStartupOffBrowserTest
    : public KoanWindowSyncStartupBrowserTest {
 public:
  KoanWindowSyncStartupOffBrowserTest()
      : KoanWindowSyncStartupBrowserTest(/*real_profiles=*/false) {}
};

class KoanWindowSyncStartupRealBrowserTest
    : public KoanWindowSyncStartupBrowserTest {
 public:
  KoanWindowSyncStartupRealBrowserTest()
      : KoanWindowSyncStartupBrowserTest(/*real_profiles=*/true) {}
};

}  // namespace

// Real profiles off, a start on the New Tab page: each Essential is one tab,
// window sync's, and the pinned list written at the next quit doesn't grow.
IN_PROC_BROWSER_TEST_F(KoanWindowSyncStartupOffBrowserTest,
                       PRE_NewTabPageStartShowsEachEssentialOnce) {
  SetStartup(SessionStartupPref::DEFAULT);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  ASSERT_TRUE(OpenEssential(Page("/title1.html"), "login=bob"));
  ASSERT_TRUE(OpenEssential(Page("/title2.html"), "seen=1"));
  StoreForRestart(2u);
}

IN_PROC_BROWSER_TEST_F(KoanWindowSyncStartupOffBrowserTest,
                       NewTabPageStartShowsEachEssentialOnce) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  WaitForSettledSync();
  const std::vector<tabs::TabInterface*> essentials = Essentials();
  ASSERT_EQ(2u, essentials.size()) << TabsText();
  EXPECT_EQ(2u, SyncedEssentials());
  std::multiset<std::string> paths;
  for (tabs::TabInterface* tab : essentials) {
    const KoanTabState* state = GetTabState(tab);
    ASSERT_TRUE(state) << TabsText();
    paths.insert(std::string(state->pinned_url.path()));
    EXPECT_EQ(host(), ProfileOf(tab->GetContents()));
  }
  EXPECT_EQ((std::multiset<std::string>{"/title1.html", "/title2.html"}), paths)
      << TabsText();
  // The active tab is the New Tab page's, not an Essential.
  EXPECT_FALSE(tabs()->GetActiveTab()->IsPinned());

  // A selected Essential loads, with its login.
  tabs::TabInterface* news = essentials[0];
  if (GetTabState(news)->pinned_url.path() != "/title1.html") {
    news = essentials[1];
  }
  ASSERT_TRUE(ShowAndLoad(news, Page("/title1.html")));
  EXPECT_EQ("login=bob; seen=1",
            content::EvalJs(news->GetContents(), "document.cookie"));

  // What the next start would read: two, not four.
  PinnedTabCodec::WritePinnedTabs(host());
  EXPECT_EQ(2u, host()->GetPrefs()->GetList(::prefs::kPinnedTabs).size());
}

// A restore start is unchanged: the session brings each Essential back once,
// with its page (not a placeholder).
IN_PROC_BROWSER_TEST_F(KoanWindowSyncStartupOffBrowserTest,
                       PRE_RestoreStartShowsEachEssentialOnce) {
  SetStartup(SessionStartupPref::LAST);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  ASSERT_TRUE(OpenEssential(Page("/title1.html"), "login=bob"));
  ASSERT_TRUE(OpenEssential(Page("/title2.html"), "seen=1"));
  StoreForRestart(2u);
  FlushSession(browser());
}

IN_PROC_BROWSER_TEST_F(KoanWindowSyncStartupOffBrowserTest,
                       RestoreStartShowsEachEssentialOnce) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  WaitForSettledSync();
  const std::vector<tabs::TabInterface*> essentials = Essentials();
  ASSERT_EQ(2u, essentials.size()) << TabsText();
  EXPECT_EQ(2u, SyncedEssentials());
  std::multiset<std::string> paths;
  for (tabs::TabInterface* tab : essentials) {
    EXPECT_FALSE(IsWindowSyncPlaceholder(tab->GetContents())) << TabsText();
    paths.insert(std::string(tab->GetContents()->GetVisibleURL().path()));
  }
  EXPECT_EQ((std::multiset<std::string>{"/title1.html", "/title2.html"}), paths)
      << TabsText();
}

// Real profiles on: Default and Work both pin the same page, each logged in
// as someone else. After a start on the New Tab page each comes back once,
// in its profile and its grid, with its own login.
IN_PROC_BROWSER_TEST_F(KoanWindowSyncStartupRealBrowserTest,
                       PRE_SameEssentialInTwoProfilesComesBackOnceEach) {
  SetStartup(SessionStartupPref::DEFAULT);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  const tab_groups::TabGroupId home = spaces()->GetSpaces()[0].id;
  ASSERT_TRUE(OpenEssential(Page("/title1.html"), "login=bob"));
  const std::optional<std::string> work_dir =
      CreateSpaceProfile(host(), u"Work");
  ASSERT_TRUE(work_dir);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return real_profiles::GetLoadedProfile(*work_dir) != nullptr; }));
  spaces()->CreateSpace(u"Office", u"", {}, std::string(), *work_dir);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  tabs::TabInterface* work_tab =
      OpenEssential(Page("/title1.html"), "login=alice");
  ASSERT_TRUE(work_tab);
  ASSERT_EQ(real_profiles::GetLoadedProfile(*work_dir),
            ProfileOf(work_tab->GetContents()));
  spaces()->SwitchTo(home);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return host()->GetPrefs()->GetList(prefs::kWorkspaceList).size() == 2u;
  }));
  StoreForRestart(2u);
}

IN_PROC_BROWSER_TEST_F(KoanWindowSyncStartupRealBrowserTest,
                       SameEssentialInTwoProfilesComesBackOnceEach) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  std::string work_dir;
  for (const auto& space : spaces()->GetSpaces()) {
    if (space.name == u"Office") {
      work_dir = spaces()->GetSpaceProfile(space.id);
    }
  }
  ASSERT_FALSE(work_dir.empty());
  Profile* work = real_profiles::GetLoadedProfile(work_dir);
  ASSERT_TRUE(work);
  WaitForSettledSync();
  const std::vector<tabs::TabInterface*> essentials = Essentials();
  ASSERT_EQ(2u, essentials.size()) << TabsText();
  EXPECT_EQ(2u, SyncedEssentials());
  tabs::TabInterface* own = nullptr;
  tabs::TabInterface* works = nullptr;
  for (tabs::TabInterface* tab : essentials) {
    const KoanTabState* state = GetTabState(tab);
    ASSERT_TRUE(state) << TabsText();
    EXPECT_EQ("/title1.html", state->pinned_url.path()) << TabsText();
    Profile* profile = ProfileOf(tab->GetContents());
    (profile == work ? works : own) = tab;
  }
  ASSERT_TRUE(own && works) << TabsText();
  EXPECT_EQ(host(), ProfileOf(own->GetContents()));
  EXPECT_EQ("", GetEssentialsGrid(own));
  EXPECT_EQ(work_dir, GetEssentialsGrid(works));
  EXPECT_FALSE(own->GetGroup());
  EXPECT_FALSE(works->GetGroup());
  // No Space was made for Work's.
  EXPECT_EQ(2u, spaces()->GetSpaces().size());

  // Each with its profile's login.
  EXPECT_EQ(std::vector<std::string>{"login=alice"}, Cookies(work));
  EXPECT_EQ(std::vector<std::string>{"login=bob"}, Cookies(host()));
  ASSERT_TRUE(ShowAndLoad(works, Page("/title1.html")));
  ASSERT_TRUE(ShowAndLoad(own, Page("/title1.html")));
  EXPECT_EQ(work, ProfileOf(works->GetContents()));
  EXPECT_EQ(host(), ProfileOf(own->GetContents()));
  EXPECT_EQ("login=alice",
            content::EvalJs(works->GetContents(), "document.cookie"));
  EXPECT_EQ("login=bob",
            content::EvalJs(own->GetContents(), "document.cookie"));
}

}  // namespace koan
