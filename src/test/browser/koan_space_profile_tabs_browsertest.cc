// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// Arc's rule for profiles (#744, .agent/notes/upstream/space-containers.md):
// a user's tab in a Space is in the Space's profile. Every path that puts a
// tab into a Space of another profile reopens it there, in place
// (koan::ReopenInSpaceProfile()): the same tab, at the same index, with its
// selection, pinned state, folder and split, its back/forward list, and the
// new profile's cookies. Agent tabs, Essentials and pages no profile holds
// keep their own rules.

#include <optional>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/test/run_until.h"
#include "base/values.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/performance_manager/public/decorators/page_live_state_decorator.h"
#include "components/performance_manager/public/graph/page_node.h"
#include "components/performance_manager/public/performance_manager.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_context_menu_command.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/visibility.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_folder_controller.h"
#include "koan/browser/ui/views/koan_pinned_tabs.h"
#include "koan/browser/ui/views/koan_space_containers.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_split_view.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/menus/simple_menu_model.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace koan {

namespace {

class KoanSpaceProfileTabsBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    SessionStartupPref::SetStartupPref(
        browser()->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
    ASSERT_TRUE(embedded_test_server()->Start());
    spaces_ = GetSpaces(browser());
    ASSERT_TRUE(spaces_);
    // One Space, or after a restart those the session brings back.
    ASSERT_TRUE(
        base::test::RunUntil([&] { return !spaces_->GetSpaces().empty(); }));
    first_ = spaces_->GetSpaces()[0].id;
  }

 protected:
  Profile* profile() { return browser()->GetProfile(); }
  TabStripModel* tab_strip() { return browser()->GetTabStripModel(); }

  // A new profile (New Profile...), Serialize()d.
  std::string AddProfile(const std::u16string& name) {
    ScopedListPrefUpdate update(profile()->GetPrefs(), prefs::kUserContainers);
    std::optional<containers::UserContainer> container =
        containers::AddUserContainer(update.Get(), name);
    return container ? containers::Serialize(container->id) : std::string();
  }

  // A new Space with `container`, shown.
  tab_groups::TabGroupId AddSpace(const std::u16string& name,
                                  const std::string& container) {
    spaces_->CreateSpace(name, u"", {}, container);
    return *spaces_->GetActiveSpace();
  }

  GURL Page(const std::string& query) {
    return embedded_test_server()->GetURL("/title1.html?" + query);
  }

  // Opens `url` in a new foreground tab of the active Space, loaded: like
  // the URL bar without a `source`, like a link's Cmd-click from `source`
  // with one.
  tabs::TabInterface* Open(const GURL& url,
                           content::WebContents* source = nullptr) {
    NavigateParams params(
        browser(), url,
        source ? ui::PAGE_TRANSITION_LINK : ui::PAGE_TRANSITION_TYPED);
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
    if (source) {
      params.source_contents = source;
      params.source_site_instance =
          source->GetPrimaryMainFrame()->GetSiteInstance();
      params.is_renderer_initiated = true;
      params.initiator_origin =
          source->GetPrimaryMainFrame()->GetLastCommittedOrigin();
    }
    ui_test_utils::NavigateToURL(&params);
    content::WebContents* contents = params.navigated_or_inserted_contents;
    if (!contents || !content::WaitForLoadStop(contents)) {
      return nullptr;
    }
    return tabs::TabInterface::GetFromContents(contents);
  }

  // Loads `url` in `tab` itself (a second entry in its history).
  bool NavigateTab(tabs::TabInterface* tab, const GURL& url) {
    return content::NavigateToURL(tab->GetContents(), url);
  }

  std::string ProfileOf(tabs::TabInterface* tab) {
    const std::optional<containers::ContainerId> container =
        containers::ContainerOf(tab->GetContents());
    return container ? containers::Serialize(*container) : std::string();
  }

  // Whether `tab` is in `container`, loaded, and its page sees that
  // profile's cookie.
  bool ShowsProfile(tabs::TabInterface* tab,
                    const std::string& container,
                    const std::string& cookie) {
    return ProfileOf(tab) == container &&
           content::WaitForLoadStop(tab->GetContents()) &&
           content::EvalJs(tab->GetContents(), "document.cookie")
                   .ExtractString() == cookie;
  }

  // Sets a cookie naming the profile `tab`'s page is in.
  void SetCookie(tabs::TabInterface* tab, const std::string& value) {
    ASSERT_TRUE(content::ExecJs(
        tab->GetContents(),
        "document.cookie = '" + value + "; max-age=3600; path=/';"));
  }

  int IndexOf(tabs::TabInterface* tab) {
    return tab_strip()->GetIndexOfTab(tab);
  }

  KoanFolderController* folders() {
    return KoanBrowserViewController::From(
               BrowserView::GetBrowserViewForBrowser(browser()))
        ->folders();
  }

  raw_ptr<KoanWorkspaceController> spaces_ = nullptr;
  tab_groups::TabGroupId first_ = tab_groups::TabGroupId::CreateEmpty();
};

}  // namespace

// Move To (the tab menu): the tab reopens in the Space's profile at once,
// the same tab, selected, with its back/forward list, and the page sees the
// new profile's cookies.
IN_PROC_BROWSER_TEST_F(KoanSpaceProfileTabsBrowserTest,
                       MoveToSpaceReopensInItsProfile) {
  const std::string work = AddProfile(u"Work");
  tabs::TabInterface* in_default = Open(Page("default"));
  ASSERT_TRUE(in_default);
  SetCookie(in_default, "who=default");
  ASSERT_TRUE(NavigateTab(in_default, Page("second")));
  const tab_groups::TabGroupId work_space = AddSpace(u"Work", work);
  tabs::TabInterface* in_work = Open(Page("work"));
  ASSERT_TRUE(in_work);
  SetCookie(in_work, "who=work");
  spaces_->SwitchTo(first_);
  ASSERT_EQ(in_default, tab_strip()->GetActiveTab());
  content::WebContents* old_contents = in_default->GetContents();

  spaces_->MoveTabsToSpace({in_default}, work_space);
  EXPECT_EQ(work_space, in_default->GetGroup());
  EXPECT_NE(old_contents, in_default->GetContents());
  EXPECT_EQ(work, ProfileOf(in_default));
  EXPECT_EQ(in_default, tab_strip()->GetActiveTab());
  EXPECT_EQ(work_space, spaces_->GetActiveSpace());
  content::NavigationController& history =
      in_default->GetContents()->GetController();
  EXPECT_EQ(2, history.GetEntryCount());
  EXPECT_EQ(1, history.GetLastCommittedEntryIndex());
  EXPECT_TRUE(ShowsProfile(in_default, work, "who=work"));
  EXPECT_EQ(Page("second"), in_default->GetContents()->GetLastCommittedURL());

  // Back, and forward again: still in Work's profile.
  ASSERT_TRUE(history.CanGoBack());
  history.GoBack();
  ASSERT_TRUE(content::WaitForLoadStop(in_default->GetContents()));
  EXPECT_EQ(Page("default"), in_default->GetContents()->GetLastCommittedURL());
  EXPECT_TRUE(ShowsProfile(in_default, work, "who=work"));
  history.GoForward();
  ASSERT_TRUE(content::WaitForLoadStop(in_default->GetContents()));
  EXPECT_EQ(Page("second"), in_default->GetContents()->GetLastCommittedURL());

  // And back to the first Space: the default profile's cookie again.
  spaces_->MoveTabsToSpace({in_default}, first_);
  EXPECT_TRUE(ShowsProfile(in_default, "", "who=default"));
  // The Work tab never moved: never reopened.
  EXPECT_EQ(work, ProfileOf(in_work));
}

// The tab menu's Move To lists the other Spaces with command ids of their
// own: views looks a command id up in the whole menu, parent first, and with
// ids from 0 "Move To > <Space>" ran "New tab below" on Linux.
IN_PROC_BROWSER_TEST_F(KoanSpaceProfileTabsBrowserTest,
                       MoveToItemsDontRunTheTabMenusCommands) {
  AddSpace(u"Work", AddProfile(u"Work"));
  AddSpace(u"Home", "");
  tabs::TabInterface* tab = Open(Page("menu"));
  ASSERT_TRUE(tab);
  ui::SimpleMenuModel menu(nullptr);
  // Upstream's tab menu commands, 0 to the last.
  for (int command = tabs::CommandNewTabToRight;
       command <= tabs::CommandToggleFocusGroup; ++command) {
    menu.AddItem(command, u"Item");
  }
  ReplaceTabGroupMenuItems(&menu, tab_strip(), IndexOf(tab));
  const std::optional<size_t> move_to =
      menu.GetIndexOfCommandId(TabStripModel::CommandAddToExistingGroup);
  ASSERT_TRUE(move_to);
  ui::MenuModel* spaces = menu.GetSubmenuModelAt(*move_to);
  ASSERT_TRUE(spaces);
  EXPECT_EQ(2u, spaces->GetItemCount());
  for (size_t i = 0; i < spaces->GetItemCount(); ++i) {
    EXPECT_FALSE(menu.GetIndexOfCommandId(spaces->GetCommandIdAt(i)))
        << spaces->GetCommandIdAt(i);
  }
}

// An about:blank page moved into a Space with a profile (found by hand: going
// to a restored about:blank entry in the profile's new SiteInstance, or
// anywhere after an about:blank it committed, failed content's
// one-partition-per-BrowsingInstance CHECK). It reopens as the new tab page,
// without its back/forward list, and what it loads next is in the profile.
IN_PROC_BROWSER_TEST_F(KoanSpaceProfileTabsBrowserTest,
                       AnAboutBlankPageMovesWithoutACrash) {
  const std::string work = AddProfile(u"Work");
  tabs::TabInterface* blank = Open(Page("before-blank"));
  ASSERT_TRUE(blank);
  ASSERT_TRUE(NavigateTab(blank, GURL(url::kAboutBlankURL)));
  const tab_groups::TabGroupId work_space = AddSpace(u"Work", work);
  tab_strip()->ActivateTabAt(IndexOf(blank));

  spaces_->MoveTabsToSpace({blank}, work_space);
  EXPECT_EQ(work_space, blank->GetGroup());
  ASSERT_TRUE(content::WaitForLoadStop(blank->GetContents()));
  EXPECT_EQ(GURL(chrome::kChromeUINewTabURL),
            blank->GetContents()->GetVisibleURL());
  EXPECT_EQ(work, ProfileOf(blank));
  ASSERT_TRUE(NavigateTab(blank, Page("after-blank")));
  EXPECT_EQ(work, ProfileOf(blank));
  // Nothing reopens it again.
  content::WebContents* contents = blank->GetContents();
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(contents, blank->GetContents());
}

// A tab drag dropped on another Space (Zen's drag across Spaces): the tabs
// stay the selection, and reopen in the Space's profile in a task of their
// own, never inside the drop.
IN_PROC_BROWSER_TEST_F(KoanSpaceProfileTabsBrowserTest,
                       DraggedTabsReopenAfterTheDrop) {
  const std::string work = AddProfile(u"Work");
  tabs::TabInterface* one = Open(Page("one"));
  tabs::TabInterface* two = Open(Page("two"));
  ASSERT_TRUE(one && two);
  const tab_groups::TabGroupId work_space = AddSpace(u"Work", work);

  spaces_->MoveDraggedTabsToSpace({one, two}, work_space);
  EXPECT_EQ(work_space, one->GetGroup());
  EXPECT_EQ(work_space, two->GetGroup());
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return ProfileOf(one) == work && ProfileOf(two) == work; }));
  EXPECT_EQ(two, tab_strip()->GetActiveTab());
  EXPECT_TRUE(tab_strip()->IsTabSelected(IndexOf(one)));
  EXPECT_TRUE(tab_strip()->IsTabSelected(IndexOf(two)));
  EXPECT_TRUE(ShowsProfile(two, work, ""));
}

// A split view moved to another Space: both panes reopen, still one split,
// and both panes show their new pages.
IN_PROC_BROWSER_TEST_F(KoanSpaceProfileTabsBrowserTest,
                       SplitViewMovesWholeIntoTheProfile) {
  const std::string work = AddProfile(u"Work");
  tabs::TabInterface* left = Open(Page("left"));
  tabs::TabInterface* right = Open(Page("right"));
  ASSERT_TRUE(left && right);
  tab_strip()->AddToNewSplit(
      {IndexOf(left)},
      split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kTabContextMenu);
  ASSERT_TRUE(left->IsSplit() && right->IsSplit());
  const split_tabs::SplitTabId split = *left->GetSplit();
  const tab_groups::TabGroupId work_space = AddSpace(u"Work", work);
  spaces_->SwitchTo(first_);
  tab_strip()->ActivateTabAt(IndexOf(right));

  spaces_->MoveTabsToSpace({left, right}, work_space);
  EXPECT_EQ(work, ProfileOf(left));
  EXPECT_EQ(work, ProfileOf(right));
  ASSERT_TRUE(left->IsSplit() && right->IsSplit());
  EXPECT_EQ(split, *left->GetSplit());
  EXPECT_EQ(split, *right->GetSplit());
  // Both panes show: the reopened pages are the ones on screen.
  EXPECT_TRUE(base::test::RunUntil([&] {
    return left->GetContents()->GetVisibility() ==
               content::Visibility::VISIBLE &&
           right->GetContents()->GetVisibility() ==
               content::Visibility::VISIBLE;
  }));
  EXPECT_TRUE(ShowsProfile(left, work, ""));
  EXPECT_TRUE(ShowsProfile(right, work, ""));
}

// Split by drag onto a tab of another Space: the dragged tab joins that
// Space and its split, and reopens in its profile after the drop.
IN_PROC_BROWSER_TEST_F(KoanSpaceProfileTabsBrowserTest,
                       SplitByDragReopensTheDraggedTab) {
  const std::string work = AddProfile(u"Work");
  tabs::TabInterface* dragged = Open(Page("dragged"));
  ASSERT_TRUE(dragged);
  AddSpace(u"Work", work);
  tabs::TabInterface* other = Open(Page("other"));
  ASSERT_TRUE(other);

  ASSERT_TRUE(SplitByDrag(BrowserView::GetBrowserViewForBrowser(browser()),
                          dragged, other,
                          split_tabs::SplitTabLayout::kSideBySide,
                          /*dragged_first=*/true));
  EXPECT_EQ(other->GetGroup(), dragged->GetGroup());
  EXPECT_TRUE(base::test::RunUntil([&] { return ProfileOf(dragged) == work; }));
  ASSERT_TRUE(dragged->IsSplit());
  EXPECT_EQ(other->GetSplit(), dragged->GetSplit());
  EXPECT_EQ(work, ProfileOf(other));
}

// Space routing: a link's tab is made in the routed Space's profile, and
// window.open()'s tab, which shares its opener's partition, reopens there
// with the page it asked for.
IN_PROC_BROWSER_TEST_F(KoanSpaceProfileTabsBrowserTest,
                       RoutedTabsAreInTheRoutesProfile) {
  const std::string work = AddProfile(u"Work");
  const tab_groups::TabGroupId work_space = AddSpace(u"Work", work);
  {
    ScopedListPrefUpdate update(profile()->GetPrefs(), prefs::kSpaceRoutes);
    base::DictValue route;
    route.Set("reference", "routed=");
    route.Set("match_type", "contains");
    route.Set("space", "Work");
    update->Append(std::move(route));
  }
  spaces_->SwitchTo(first_);
  tabs::TabInterface* opener = Open(Page("opener"));
  ASSERT_TRUE(opener);
  ASSERT_EQ(first_, opener->GetGroup());

  // A link (Cmd-click): made in Work's profile, then routed, not reopened.
  content::WebContents* linked = nullptr;
  {
    NavigateParams params(browser(), Page("routed=link"),
                          ui::PAGE_TRANSITION_LINK);
    params.disposition = WindowOpenDisposition::kNewBackgroundTab;
    params.source_contents = opener->GetContents();
    params.source_site_instance =
        opener->GetContents()->GetPrimaryMainFrame()->GetSiteInstance();
    params.is_renderer_initiated = true;
    params.initiator_origin =
        opener->GetContents()->GetPrimaryMainFrame()->GetLastCommittedOrigin();
    ui_test_utils::NavigateToURL(&params);
    linked = params.navigated_or_inserted_contents;
  }
  ASSERT_TRUE(linked);
  EXPECT_EQ(containers::SpaceContainerFromString(work),
            containers::ContainerOf(linked));
  tabs::TabInterface* linked_tab = tabs::TabInterface::GetFromContents(linked);
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return linked_tab->GetGroup() == work_space; }));
  EXPECT_EQ(linked, linked_tab->GetContents());

  // window.open(): routed on its first navigation, after Arc's question
  // (#756: it shares its opener's profile), and reopened in Work.
  const int count = tab_strip()->count();
  ASSERT_TRUE(content::ExecJs(opener->GetContents(),
                              "window.open('/title1.html?routed=popup');"));
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kMove));
  tabs::TabInterface* popup = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    if (tab_strip()->count() <= count) {
      return false;
    }
    for (tabs::TabInterface* tab : *tab_strip()) {
      if (tab->GetGroup() == work_space &&
          tab->GetContents()->GetVisibleURL().query() == "routed=popup") {
        popup = tab;
      }
    }
    return popup && ProfileOf(popup) == work;
  }));
  // Shown, it loads its page in Work's profile.
  spaces_->SwitchTo(work_space);
  tab_strip()->ActivateTabAt(IndexOf(popup));
  EXPECT_TRUE(ShowsProfile(popup, work, ""));
  EXPECT_EQ("routed=popup",
            popup->GetContents()->GetLastCommittedURL().query());
  EXPECT_EQ(first_, opener->GetGroup());
  EXPECT_EQ("", ProfileOf(opener));
}

// A page's links open in its Space's profile, also from an Essential of
// another profile shown in every Space (the setting off), which used to
// spread that profile into the Space.
IN_PROC_BROWSER_TEST_F(KoanSpaceProfileTabsBrowserTest,
                       AnEssentialsLinksOpenInTheSpacesProfile) {
  KoanPinnedTabController* pinned = GetPinnedTabs(browser());
  ASSERT_TRUE(pinned);
  profile()->GetPrefs()->SetBoolean(prefs::kWorkspacesSeparateEssentials,
                                    false);
  const std::string work = AddProfile(u"Work");
  tabs::TabInterface* essential = Open(Page("essential"));
  ASSERT_TRUE(essential);
  pinned->AddToEssentials(essential);
  ASSERT_TRUE(essential->IsPinned());
  const tab_groups::TabGroupId work_space = AddSpace(u"Work", work);
  tab_strip()->ActivateTabAt(IndexOf(essential));
  // (The Essential keeps its own profile.)
  EXPECT_EQ("", ProfileOf(essential));

  tabs::TabInterface* link =
      Open(Page("from-essential"), essential->GetContents());
  ASSERT_TRUE(link);
  EXPECT_EQ(work, ProfileOf(link));
  EXPECT_TRUE(
      base::test::RunUntil([&] { return link->GetGroup() == work_space; }));
  EXPECT_EQ(work, ProfileOf(link));
  EXPECT_EQ("", ProfileOf(essential));
}

// Set Profile: every tab of the Space reopens in the new profile in place,
// keeping its index, the selection, its pinned state, folder and split, and
// its history. Then back to Default.
IN_PROC_BROWSER_TEST_F(KoanSpaceProfileTabsBrowserTest,
                       SetProfileReopensEveryTabInPlace) {
  const std::string work = AddProfile(u"Work");
  const tab_groups::TabGroupId space = AddSpace(u"Space", "");
  tabs::TabInterface* kept_pinned = Open(Page("pinned"));
  tabs::TabInterface* in_folder = Open(Page("folder"));
  tabs::TabInterface* left = Open(Page("left"));
  tabs::TabInterface* right = Open(Page("right"));
  tabs::TabInterface* with_history = Open(Page("one"));
  ASSERT_TRUE(kept_pinned && in_folder && left && right && with_history);
  ASSERT_TRUE(NavigateTab(with_history, Page("two")));
  SetCookie(with_history, "who=default");
  GetPinnedTabs(browser())->PinInSpace(kept_pinned);
  // (A split is of the given tabs and the active one.)
  tab_strip()->ActivateTabAt(IndexOf(right));
  ASSERT_TRUE(IsPinnedInSpace(kept_pinned));
  const int folder =
      folders()->CreateFolder({in_folder}, /*parent=*/0, space, u"Folder",
                              /*rename=*/false);
  ASSERT_NE(0, folder);
  ASSERT_EQ(folder, folders()->GetFolderOf(in_folder));
  tab_strip()->AddToNewSplit(
      {IndexOf(left)},
      split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kTabContextMenu);
  ASSERT_TRUE(left->IsSplit());
  const split_tabs::SplitTabId split = *left->GetSplit();
  tab_strip()->ActivateTabAt(IndexOf(with_history));
  // Settled: the folder's and pinned tabs' places.
  base::RunLoop().RunUntilIdle();
  const std::vector<tabs::TabInterface*> all = {kept_pinned, in_folder, left,
                                                right, with_history};
  std::vector<int> indices;
  for (tabs::TabInterface* tab : all) {
    indices.push_back(IndexOf(tab));
  }
  EXPECT_EQ(0, spaces_->CountTabsLosingState(space, work));

  // (After Arc's question, #756.)
  spaces_->ChangeSpaceProfile(space, work);
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kMove));
  EXPECT_EQ(work, spaces_->GetSpaceContainer(space));
  for (size_t i = 0; i < all.size(); ++i) {
    EXPECT_EQ(work, ProfileOf(all[i])) << i;
    EXPECT_EQ(indices[i], IndexOf(all[i])) << i;
    EXPECT_EQ(space, all[i]->GetGroup()) << i;
  }
  EXPECT_EQ(with_history, tab_strip()->GetActiveTab());
  EXPECT_TRUE(IsPinnedInSpace(kept_pinned));
  EXPECT_EQ(folder, folders()->GetFolderOf(in_folder));
  ASSERT_TRUE(left->IsSplit() && right->IsSplit());
  EXPECT_EQ(split, *left->GetSplit());
  EXPECT_EQ(split, *right->GetSplit());
  EXPECT_EQ(2, with_history->GetContents()->GetController().GetEntryCount());
  EXPECT_TRUE(ShowsProfile(with_history, work, ""));
  SetCookie(with_history, "who=work");

  // Some time later, still all in place (the next updates leave them).
  base::RunLoop().RunUntilIdle();
  for (size_t i = 0; i < all.size(); ++i) {
    EXPECT_EQ(indices[i], IndexOf(all[i])) << i;
  }

  // Back to Default: the default profile's cookie, and its history.
  spaces_->ChangeSpaceProfile(space, std::string());
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kMove));
  EXPECT_TRUE(ShowsProfile(with_history, "", "who=default"));
  with_history->GetContents()->GetController().GoBack();
  ASSERT_TRUE(content::WaitForLoadStop(with_history->GetContents()));
  EXPECT_EQ(Page("one"), with_history->GetContents()->GetLastCommittedURL());
  EXPECT_EQ("", ProfileOf(with_history));
}

// Set Profile asks first (Arc's question, #756) and says when a tab would
// lose what it holds (here a camera capture; also unsaved form input, media
// playing, ...): nothing changes until the answer is Move. A DevTools client
// attached to it (agent control, automation, this test's own harness) isn't
// such a reason.
IN_PROC_BROWSER_TEST_F(KoanSpaceProfileTabsBrowserTest,
                       SetProfileAsksFirstWhenATabHoldsState) {
  const std::string work = AddProfile(u"Work");
  const tab_groups::TabGroupId space = AddSpace(u"Space", "");
  tabs::TabInterface* busy = Open(Page("busy"));
  ASSERT_TRUE(busy);
  content::WebContents* busy_contents = busy->GetContents();
  performance_manager::PageLiveStateDecorator::SetIsDevToolsOpen(busy_contents,
                                                                 true);
  EXPECT_EQ(0, spaces_->CountTabsLosingState(space, work));
  base::WeakPtr<performance_manager::PageNode> page =
      performance_manager::PerformanceManager::GetPrimaryPageNodeForWebContents(
          busy_contents);
  ASSERT_TRUE(page);
  performance_manager::PageLiveStateDecorator::Data::GetOrCreateForPageNode(
      page.get())
      ->SetIsCapturingVideoForTesting(true);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return spaces_->CountTabsLosingState(space, work) == 1; }));
  // Not if the profile stays.
  EXPECT_EQ(0, spaces_->CountTabsLosingState(space, std::string()));

  // The question shows: nothing changed yet.
  spaces_->ChangeSpaceProfile(space, work);
  ASSERT_TRUE(ProfileMoveQuestionShows());
  EXPECT_EQ("", spaces_->GetSpaceContainer(space));
  EXPECT_EQ(busy_contents, busy->GetContents());
  EXPECT_EQ("", ProfileOf(busy));
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kCancel));
  EXPECT_EQ("", spaces_->GetSpaceContainer(space));
  EXPECT_EQ(busy_contents, busy->GetContents());

  // Change Profile.
  spaces_->ChangeSpaceProfile(space, work);
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kMove));
  EXPECT_EQ(work, spaces_->GetSpaceContainer(space));
  EXPECT_EQ(work, ProfileOf(busy));
}

// Deleting a Space closes its tabs (Zen): none of them lands in another
// Space, and the other Spaces' tabs stay as they are.
IN_PROC_BROWSER_TEST_F(KoanSpaceProfileTabsBrowserTest,
                       DeletingASpaceMovesNoTabElsewhere) {
  const std::string work = AddProfile(u"Work");
  tabs::TabInterface* in_default = Open(Page("default"));
  ASSERT_TRUE(in_default);
  content::WebContents* default_contents = in_default->GetContents();
  const tab_groups::TabGroupId work_space = AddSpace(u"Work", work);
  ASSERT_TRUE(Open(Page("work-one")));
  ASSERT_TRUE(Open(Page("work-two")));

  spaces_->DeleteSpaceForSync(work_space);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  base::RunLoop().RunUntilIdle();
  for (tabs::TabInterface* tab : *tab_strip()) {
    EXPECT_NE(work, ProfileOf(tab));
    EXPECT_NE("work-one", tab->GetContents()->GetVisibleURL().query());
    EXPECT_NE("work-two", tab->GetContents()->GetVisibleURL().query());
  }
  EXPECT_EQ(default_contents, in_default->GetContents());
  EXPECT_EQ(first_, in_default->GetGroup());
}

// A folder moved to another Space (Change Space): its tabs reopen in that
// Space's profile and stay in the folder. Convert to Space: the new Space
// takes the folder's Space's profile, so its tabs stay as they are.
IN_PROC_BROWSER_TEST_F(KoanSpaceProfileTabsBrowserTest,
                       FoldersFollowTheirSpacesProfile) {
  const std::string work = AddProfile(u"Work");
  tabs::TabInterface* tab = Open(Page("in-folder"));
  ASSERT_TRUE(tab);
  const int folder = folders()->CreateFolder({tab}, /*parent=*/0, first_,
                                             u"Folder", /*rename=*/false);
  ASSERT_NE(0, folder);
  const tab_groups::TabGroupId work_space = AddSpace(u"Work", work);

  folders()->ChangeSpace(folder, work_space);
  EXPECT_EQ(work_space, tab->GetGroup());
  EXPECT_TRUE(base::test::RunUntil([&] { return ProfileOf(tab) == work; }));
  EXPECT_EQ(folder, folders()->GetFolderOf(tab));

  content::WebContents* before = tab->GetContents();
  folders()->ConvertToSpace(folder);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 3));
  ASSERT_TRUE(tab->GetGroup());
  EXPECT_NE(work_space, *tab->GetGroup());
  EXPECT_EQ(work, spaces_->GetSpaceContainer(*tab->GetGroup()));
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(before, tab->GetContents());
  EXPECT_EQ(work, ProfileOf(tab));
}

// Whatever path puts a tab into a Space (here upstream's group API, as
// window sync, pinned tabs' regrouping and an extension's tabs.group() use
// it), the next update reopens it in the Space's profile. A page no profile
// holds stays where upstream put it.
IN_PROC_BROWSER_TEST_F(KoanSpaceProfileTabsBrowserTest,
                       AnyOtherPathEndsInTheSpacesProfile) {
  const std::string work = AddProfile(u"Work");
  tabs::TabInterface* web = Open(Page("web"));
  ASSERT_TRUE(web);
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("chrome://version/"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  tabs::TabInterface* settings = tab_strip()->GetActiveTab();
  content::WebContents* settings_contents = settings->GetContents();
  const tab_groups::TabGroupId work_space = AddSpace(u"Work", work);

  tab_strip()->AddToExistingGroup({IndexOf(web)}, work_space,
                                  /*add_to_end=*/true);
  tab_strip()->AddToExistingGroup({IndexOf(settings)}, work_space,
                                  /*add_to_end=*/true);
  EXPECT_TRUE(base::test::RunUntil([&] { return ProfileOf(web) == work; }));
  EXPECT_EQ(work_space, web->GetGroup());
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(settings_contents, settings->GetContents());
  EXPECT_EQ("", ProfileOf(settings));
}

// After a restart, a tab that was reopened in a Space's profile comes back
// in it, with its history and the profile's login.
IN_PROC_BROWSER_TEST_F(KoanSpaceProfileTabsBrowserTest,
                       PRE_ReopenedTabsComeBackInTheirProfile) {
  const std::string work = AddProfile(u"Work");
  tabs::TabInterface* moved = Open(Page("restored-one"));
  ASSERT_TRUE(moved);
  ASSERT_TRUE(NavigateTab(moved, Page("restored-two")));
  const tab_groups::TabGroupId work_space = AddSpace(u"Work", work);
  tabs::TabInterface* in_work = Open(Page("work"));
  ASSERT_TRUE(in_work);
  SetCookie(in_work, "who=work");
  spaces_->MoveTabsToSpace({moved}, work_space);
  ASSERT_TRUE(ShowsProfile(moved, work, "who=work"));
  for (tabs::TabInterface* tab : *tab_strip()) {
    ASSERT_TRUE(content::WaitForLoadStop(tab->GetContents()));
  }
  base::RunLoop().RunUntilIdle();
  FlushSession(browser());
}

IN_PROC_BROWSER_TEST_F(KoanSpaceProfileTabsBrowserTest,
                       ReopenedTabsComeBackInTheirProfile) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  const tab_groups::TabGroupId work_space = spaces_->GetSpaces()[1].id;
  const std::string work = spaces_->GetSpaceContainer(work_space);
  ASSERT_FALSE(work.empty());
  tabs::TabInterface* restored = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    for (int index : TabsOfSpace(tab_strip(), work_space)) {
      tabs::TabInterface* tab = tab_strip()->GetTabAtIndex(index);
      if (tab->GetContents()->GetVisibleURL().query() == "restored-two") {
        restored = tab;
      }
    }
    return restored != nullptr;
  }));
  EXPECT_EQ(work, ProfileOf(restored));
  EXPECT_EQ(2, restored->GetContents()->GetController().GetEntryCount());
  tab_strip()->ActivateTabAt(IndexOf(restored));
  EXPECT_TRUE(ShowsProfile(restored, work, "who=work"));
  // Nothing reopens it again after the restore.
  content::WebContents* contents = restored->GetContents();
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(contents, restored->GetContents());
}

}  // namespace koan
