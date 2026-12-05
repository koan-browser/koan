// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// The first page a user opens in a Space with a profile right after a start
// is in that profile (#776), however Koan starts: on about:blank, on a page,
// with the Spaces from koan.workspaces.list or from a session restore. As
// the user does it: a real click on the Space's button in the bottom bar (the
// mouse through Aura, as Wayland's events come), Ctrl+T, an address typed in
// the URL bar, Enter. Then the issue's check: another Space of the default
// profile sets the same site's cookie, and the first page still reads its own.
//
// A start on about:blank opens the floating URL bar for that empty page
// (KoanUrlBarController::OpenOnStartup()). Its backdrop took the click on the
// Space's button and only closed the bar: the user stayed in the Space they
// were in, and the page they typed next opened there, in its profile. Zen's
// floating bar has no backdrop; the click both closes it and switches.

#include <string>

#include "base/strings/string_util.h"
#include "base/test/run_until.h"
#include "base/values.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_session_data.h"
#include "koan/browser/ui/views/koan_space_bar.h"
#include "koan/browser/ui/views/koan_url_bar_controller.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/aura/window.h"
#include "ui/events/test/event_generator.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace koan {

namespace {

class KoanSpaceFirstTabBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    // Serving before the browser starts: a launch URL names it, and the
    // browser waits for its first page before the test.
    ASSERT_TRUE(embedded_test_server()->Start());
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(spaces());
    ASSERT_TRUE(
        base::test::RunUntil([&] { return !spaces()->GetSpaces().empty(); }));
  }

 protected:
  Profile* profile() { return browser()->GetProfile(); }
  TabStripModel* tab_strip() { return browser()->GetTabStripModel(); }
  KoanWorkspaceController* spaces() { return GetSpaces(browser()); }
  BrowserView* browser_view() {
    return BrowserView::GetBrowserViewForBrowser(browser());
  }
  KoanUrlBarController* url_bar() {
    return KoanBrowserViewController::From(browser_view())->url_bar();
  }

  GURL Page(const std::string& query) {
    return embedded_test_server()->GetURL("/title1.html?" + query);
  }

  // The PRE_ step: the Spaces Start and A (profile Alpha), Start shown, as
  // scripts/e2e/prefs/space_containers.json has them, stored in
  // koan.workspaces.list; the next start restores the session or not.
  void MakeSpaces(SessionStartupPref::Type startup) {
    const tab_groups::TabGroupId start = spaces()->GetSpaces()[0].id;
    std::string alpha;
    {
      ScopedListPrefUpdate update(profile()->GetPrefs(),
                                  prefs::kUserContainers);
      const std::optional<containers::UserContainer> container =
          containers::AddUserContainer(update.Get(), u"Alpha");
      ASSERT_TRUE(container);
      alpha = containers::Serialize(container->id);
    }
    spaces()->CreateSpace(u"A", u"", {}, alpha);
    spaces()->SwitchTo(start);
    ASSERT_TRUE(base::test::RunUntil([&] {
      const base::ListValue& list =
          profile()->GetPrefs()->GetList(prefs::kWorkspaceList);
      return list.size() == 2u &&
             list[0].GetDict().FindBool("active").value_or(false) &&
             list[1].GetDict().FindString("container") &&
             *list[1].GetDict().FindString("container") == alpha;
    }));
    SessionStartupPref::SetStartupPref(profile(), SessionStartupPref(startup));
    // Every tab with its first page committed before the session is saved:
    // the session keeps a tab only with a navigation, and A's empty tab is a
    // new page loading in Alpha (MatchEmptyTabsToSpaceContainers()). Saved
    // before that, A had no tab in the session and didn't come back (#786).
    ASSERT_TRUE(base::test::RunUntil([&] {
      for (tabs::TabInterface* tab : *tab_strip()) {
        content::NavigationController& controller =
            tab->GetContents()->GetController();
        if (controller.GetLastCommittedEntry()->IsInitialEntry() ||
            tab->GetContents()->IsLoading()) {
          return false;
        }
      }
      return true;
    }));
    FlushSession(browser());
  }

  // The Space called `name`.
  std::optional<tab_groups::TabGroupId> SpaceNamed(const std::u16string& name) {
    for (const KoanWorkspaceController::SpaceInfo& space :
         spaces()->GetSpaces()) {
      if (space.name == name) {
        return space.id;
      }
    }
    return std::nullopt;
  }

  // Each tab of the window: its URL, container, Space and Koan session data
  // (for a failure's message).
  std::string DescribeTabs() {
    std::string out;
    for (int i = 0; i < tab_strip()->count(); ++i) {
      tabs::TabInterface* tab = tab_strip()->GetTabAtIndex(i);
      out += "\n  " + tab->GetContents()->GetVisibleURL().spec() + " [" +
             ProfileOf(tab) + "] " +
             (tab->GetGroup() ? tab->GetGroup()->ToString() : "-");
      for (const auto& [key, data] : GetTabSessionData(tab->GetContents())) {
        out += " " + key + "=" + data;
      }
    }
    return out;
  }

  // A real click on `space`'s button in the bottom bar.
  void ClickSpaceButton(const tab_groups::TabGroupId& space) {
    views::View* button = nullptr;
    ASSERT_TRUE(base::test::RunUntil([&] {
      button = spaces()->space_bar()
                   ? spaces()->space_bar()->GetSpaceButtonForTesting(space)
                   : nullptr;
      return button && button->IsDrawn() && !button->bounds().IsEmpty();
    }));
    ui::test::EventGenerator generator(
        browser_view()->GetWidget()->GetNativeWindow()->GetRootWindow());
    generator.MoveMouseTo(button->GetBoundsInScreen().CenterPoint());
    generator.ClickLeftButton();
  }

  // Ctrl+T, `url` typed in the URL bar, Enter: the new page's tab, loaded.
  tabs::TabInterface* OpenTyped(const GURL& url) {
    // (Showing a Space on its empty tab may have opened the bar for a new tab
    // already; Ctrl+T would close it again, Zen's toggle.)
    if (!url_bar()->is_new_tab()) {
      chrome::ExecuteCommand(browser(), IDC_NEW_TAB);
    }
    ui_test_utils::SendToOmniboxAndSubmit(browser(), url.spec());
    tabs::TabInterface* opened = nullptr;
    const bool found = base::test::RunUntil([&] {
      for (tabs::TabInterface* tab : *tab_strip()) {
        if (tab->GetContents()->GetVisibleURL() == url) {
          opened = tab;
        }
      }
      return opened != nullptr;
    });
    if (!found || !content::WaitForLoadStop(opened->GetContents())) {
      return nullptr;
    }
    return opened;
  }

  std::string ProfileOf(tabs::TabInterface* tab) {
    const std::optional<containers::ContainerId> container =
        containers::ContainerOf(tab->GetContents());
    return container ? containers::Serialize(*container) : std::string();
  }

  std::string Cookie(tabs::TabInterface* tab) {
    return content::EvalJs(tab->GetContents(), "document.cookie")
        .ExtractString();
  }

  void SetCookie(tabs::TabInterface* tab, const std::string& value) {
    ASSERT_TRUE(content::ExecJs(
        tab->GetContents(),
        "document.cookie = '" + value + "; max-age=3600; path=/';"));
  }

  // The issue's steps, from a start: A's button, a typed page there (in
  // Alpha), then Start's, the same site's page there (in the default
  // profile); each keeps its own cookie. `bar_open`: with the floating URL
  // bar open over the page shown, as a start on about:blank leaves it.
  void FirstPageInA(bool bar_open) {
    // A, and Start before it. (A session restore with a launch tab can have
    // a Space of its own for that tab for a while, until it merges.)
    ASSERT_TRUE(base::test::RunUntil([&] {
      return SpaceNamed(u"A") && spaces()->GetSpaces().size() >= 2u;
    })) << base::JoinString(SpaceNames(browser()), u",")
        << DescribeTabs();
    const std::optional<tab_groups::TabGroupId> a = SpaceNamed(u"A");
    ASSERT_TRUE(a);
    const tab_groups::TabGroupId start = spaces()->GetSpaces()[0].id == *a
                                             ? spaces()->GetSpaces()[1].id
                                             : spaces()->GetSpaces()[0].id;
    ASSERT_TRUE(spaces()->GetSpaceContainer(start).empty())
        << base::JoinString(SpaceNames(browser()), u",");
    const std::string alpha = spaces()->GetSpaceContainer(*a);
    ASSERT_FALSE(alpha.empty());
    // (A session restore shows the Space shown last, Start; its launch tab
    // may have shown another.)
    if (spaces()->GetActiveSpace() != start) {
      spaces()->SwitchTo(start);
    }
    if (bar_open && !url_bar()->is_new_tab()) {
      ASSERT_TRUE(url_bar()->OpenForNewTab());
    }
    ASSERT_EQ(bar_open, url_bar()->is_open());

    ClickSpaceButton(*a);
    ASSERT_TRUE(base::test::RunUntil([&] {
      return spaces()->GetActiveSpace() == *a;
    })) << "the click on A's button left Start shown";

    tabs::TabInterface* in_a = OpenTyped(Page("alpha"));
    ASSERT_TRUE(in_a);
    EXPECT_EQ(*a, in_a->GetGroup());
    EXPECT_EQ(alpha, ProfileOf(in_a));
    SetCookie(in_a, "profile=Alpha");

    ClickSpaceButton(start);
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return spaces()->GetActiveSpace() == start; }));
    tabs::TabInterface* in_start = OpenTyped(Page("default"));
    ASSERT_TRUE(in_start);
    EXPECT_EQ(start, in_start->GetGroup());
    EXPECT_EQ("", ProfileOf(in_start));
    EXPECT_EQ("", Cookie(in_start));
    SetCookie(in_start, "profile=Default");

    EXPECT_EQ("profile=Alpha", Cookie(in_a));
    EXPECT_EQ("profile=Default", Cookie(in_start));
  }
};

// A start on about:blank (InProcessBrowserTest's launch URL) without a
// session restore: the stored Spaces come back, the floating bar is open.
IN_PROC_BROWSER_TEST_F(KoanSpaceFirstTabBrowserTest,
                       PRE_StartOnAboutBlankFirstPageInItsProfile) {
  MakeSpaces(SessionStartupPref::DEFAULT);
}

IN_PROC_BROWSER_TEST_F(KoanSpaceFirstTabBrowserTest,
                       StartOnAboutBlankFirstPageInItsProfile) {
  FirstPageInA(/*bar_open=*/true);
}

// A start with session restore: the Spaces come back from the session.
IN_PROC_BROWSER_TEST_F(KoanSpaceFirstTabBrowserTest,
                       PRE_StartWithSessionRestoreFirstPageInItsProfile) {
  MakeSpaces(SessionStartupPref::LAST);
}

IN_PROC_BROWSER_TEST_F(KoanSpaceFirstTabBrowserTest,
                       StartWithSessionRestoreFirstPageInItsProfile) {
  FirstPageInA(/*bar_open=*/url_bar()->is_open());
}

// A start on a page, without a session restore: no bar opens at the start.
class KoanSpaceFirstTabLaunchUrlBrowserTest
    : public KoanSpaceFirstTabBrowserTest {
 public:
  KoanSpaceFirstTabLaunchUrlBrowserTest() {
    set_open_about_blank_on_browser_launch(false);
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    KoanSpaceFirstTabBrowserTest::SetUpCommandLine(command_line);
    command_line->AppendArg(Page("launch").spec());
  }
};

IN_PROC_BROWSER_TEST_F(KoanSpaceFirstTabLaunchUrlBrowserTest,
                       PRE_StartOnAPageFirstPageInItsProfile) {
  MakeSpaces(SessionStartupPref::DEFAULT);
}

IN_PROC_BROWSER_TEST_F(KoanSpaceFirstTabLaunchUrlBrowserTest,
                       StartOnAPageFirstPageInItsProfile) {
  FirstPageInA(/*bar_open=*/false);
}

// The same with the bar open (Ctrl+T before the click): the click on the
// Space's button still switches.
IN_PROC_BROWSER_TEST_F(KoanSpaceFirstTabLaunchUrlBrowserTest,
                       PRE_StartOnAPageBarOpenFirstPageInItsProfile) {
  MakeSpaces(SessionStartupPref::DEFAULT);
}

IN_PROC_BROWSER_TEST_F(KoanSpaceFirstTabLaunchUrlBrowserTest,
                       StartOnAPageBarOpenFirstPageInItsProfile) {
  FirstPageInA(/*bar_open=*/true);
}

}  // namespace

}  // namespace koan
