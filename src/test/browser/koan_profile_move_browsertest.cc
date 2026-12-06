// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// Arc's ConfirmInterProfileMoveDialog (#756, tracker #742,
// .agent/notes/upstream/profiles-arc.md §1.5): a user's move of a tab into a
// Space of another profile asks first, since the tab reopens there (Move To,
// a drop on a Space, a split by drag, a route, the quick window's Move, Set
// Profile). Cancel leaves the tab where it was, in its profile; Move reopens
// it in the Space's profile with its back/forward list; "Don't ask again"
// turns the question off for good (prefs::kAskBeforeProfileMove). New tabs,
// restores and the Spaces update's repairs never ask. With kKoanRealProfiles
// the move crosses real profiles: a new tab takes the old one's place (its
// Space, index, selection, pinned state, folder and split), never a swap of
// another profile's contents into the tab (tab_model.cc's CHECK).

#include <optional>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_context_menu_command.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_folder_controller.h"
#include "koan/browser/ui/views/koan_pinned_tabs.h"
#include "koan/browser/ui/views/koan_profile_move_question.h"
#include "koan/browser/ui/views/koan_quick_window_controller.h"
#include "koan/browser/ui/views/koan_space_profiles.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_tab_drag.h"
#include "koan/browser/ui/views/koan_tab_unload.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/menus/simple_menu_model.h"
#include "url/gurl.h"

namespace koan {

namespace {

// What both fixtures share: Spaces, pages, cookies and the user's ways of
// moving a tab.
class KoanProfileMoveTestBase : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    SessionStartupPref::SetStartupPref(
        profile(), SessionStartupPref(SessionStartupPref::LAST));
    ASSERT_TRUE(embedded_test_server()->Start());
    spaces_ = GetSpaces(browser());
    ASSERT_TRUE(spaces_);
    ASSERT_TRUE(
        base::test::RunUntil([&] { return !spaces_->GetSpaces().empty(); }));
    first_ = spaces_->GetSpaces()[0].id;
  }

 protected:
  Profile* profile() { return browser()->GetProfile(); }
  TabStripModel* tab_strip() { return browser()->GetTabStripModel(); }
  PrefService* prefs() { return profile()->GetPrefs(); }

  GURL Page(const std::string& query) {
    return embedded_test_server()->GetURL("/title1.html?" + query);
  }

  // Opens `url` in a new foreground tab of the active Space, loaded.
  tabs::TabInterface* Open(const GURL& url) {
    NavigateParams params(browser(), url, ui::PAGE_TRANSITION_TYPED);
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
    ui_test_utils::NavigateToURL(&params);
    content::WebContents* contents = params.navigated_or_inserted_contents;
    if (!contents || !content::WaitForLoadStop(contents)) {
      return nullptr;
    }
    return tabs::TabInterface::GetFromContents(contents);
  }

  int IndexOf(tabs::TabInterface* tab) {
    return tab_strip()->GetIndexOfTab(tab);
  }

  void SetCookie(tabs::TabInterface* tab, const std::string& value) {
    ASSERT_TRUE(content::ExecJs(
        tab->GetContents(),
        "document.cookie = '" + value + "; max-age=3600; path=/';"));
  }

  // The cookie `tab`'s page sees, once loaded.
  std::string CookieOf(tabs::TabInterface* tab) {
    if (!content::WaitForLoadStop(tab->GetContents())) {
      return "(not loaded)";
    }
    return content::EvalJs(tab->GetContents(), "document.cookie")
        .ExtractString();
  }

  // Move To > `space` in the tab menu of `tab`, as a click on it.
  void ClickMoveTo(tabs::TabInterface* tab,
                   const tab_groups::TabGroupId& space) {
    ui::SimpleMenuModel menu(nullptr);
    for (int command = tabs::CommandNewTabToRight;
         command <= tabs::CommandToggleFocusGroup; ++command) {
      menu.AddItem(command, u"Item");
    }
    tab_strip()->ActivateTabAt(IndexOf(tab));
    ReplaceTabGroupMenuItems(&menu, tab_strip(), IndexOf(tab));
    const std::optional<size_t> move_to =
        menu.GetIndexOfCommandId(TabStripModel::CommandAddToExistingGroup);
    ASSERT_TRUE(move_to);
    ui::MenuModel* targets = menu.GetSubmenuModelAt(*move_to);
    ASSERT_TRUE(targets);
    const std::u16string name = spaces_->GetSpace(space)->name;
    for (size_t i = 0; i < targets->GetItemCount(); ++i) {
      if (targets->GetLabelAt(i).ends_with(name)) {
        targets->ActivatedAt(i);
        return;
      }
    }
    FAIL() << "no Move To item for the Space";
  }

  // Koan's tab drag of `tab` let go on the sidebar with `space` shown (the
  // drop after a Space switch), or onto the row of `split_with`.
  void DragAndDrop(tabs::TabInterface* tab,
                   const tab_groups::TabGroupId& space,
                   tabs::TabInterface* split_with = nullptr) {
    KoanTabDrag* drag = spaces_->tab_drag();
    ASSERT_TRUE(drag);
    ASSERT_TRUE(drag->StartForTesting(tab));
    if (!split_with) {
      drag->SwitchSpaceForTesting(space);
    }
    drag->DropForTesting(split_with);
  }

  raw_ptr<KoanWorkspaceController> spaces_ = nullptr;
  tab_groups::TabGroupId first_ = tab_groups::TabGroupId::CreateEmpty();
};

// Containers (kKoanRealProfiles off): a Space's profile is a partition of
// the window's profile.
class KoanProfileMoveBrowserTest : public KoanProfileMoveTestBase {
 public:
  KoanProfileMoveBrowserTest() {
    features_.InitAndDisableFeature(features::kKoanRealProfiles);
  }

 protected:
  // A new profile (New Profile...), Serialize()d.
  std::string AddProfile(const std::u16string& name) {
    ScopedListPrefUpdate update(prefs(), prefs::kUserContainers);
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

  std::string ProfileOf(tabs::TabInterface* tab) {
    const std::optional<containers::ContainerId> container =
        containers::ContainerOf(tab->GetContents());
    return container ? containers::Serialize(*container) : std::string();
  }

 private:
  base::test::ScopedFeatureList features_;
};

// Real profiles: the Office Space uses the Work profile.
class KoanProfileMoveRealBrowserTest : public KoanProfileMoveTestBase {
 public:
  KoanProfileMoveRealBrowserTest() {
    features_.InitAndEnableFeature(features::kKoanRealProfiles);
  }

  void SetUpOnMainThread() override {
    KoanProfileMoveTestBase::SetUpOnMainThread();
    const std::optional<std::string> dir =
        CreateSpaceProfile(profile(), u"Work");
    ASSERT_TRUE(dir);
    work_dir_ = *dir;
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return real_profiles::GetLoadedProfile(work_dir_) != nullptr; }));
    work_ = real_profiles::GetLoadedProfile(work_dir_);
    spaces_->CreateSpace(u"Office", u"", {}, std::string(), work_dir_);
    ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
    office_ = *spaces_->GetActiveSpace();
    spaces_->SwitchTo(first_);
  }

 protected:
  Profile* ProfileOf(tabs::TabInterface* tab) {
    return Profile::FromBrowserContext(tab->GetContents()->GetBrowserContext());
  }

  std::string work_dir_;
  raw_ptr<Profile> work_ = nullptr;
  tab_groups::TabGroupId office_ = tab_groups::TabGroupId::CreateEmpty();

 private:
  base::test::ScopedFeatureList features_;
};

}  // namespace

// --- Containers (kKoanRealProfiles off) ---

// Move To a Space of another profile asks. Cancel: the tab stays where it
// was, the same page in its profile. Move: it reopens in the Space's
// profile, with its back/forward list and that profile's cookie.
IN_PROC_BROWSER_TEST_F(KoanProfileMoveBrowserTest, MoveToAsksFirst) {
  const std::string work = AddProfile(u"Work");
  const tab_groups::TabGroupId work_space = AddSpace(u"Work", work);
  tabs::TabInterface* in_work = Open(Page("work"));
  ASSERT_TRUE(in_work);
  SetCookie(in_work, "who=work");
  spaces_->SwitchTo(first_);
  tabs::TabInterface* tab = Open(Page("one"));
  ASSERT_TRUE(tab);
  SetCookie(tab, "who=default");
  ASSERT_TRUE(content::NavigateToURL(tab->GetContents(), Page("two")));
  content::WebContents* contents = tab->GetContents();
  EXPECT_TRUE(spaces_->AsksBeforeMove({tab}, work_space));
  // (Not into its own Space.)
  EXPECT_FALSE(spaces_->AsksBeforeMove({tab}, first_));

  ClickMoveTo(tab, work_space);
  ASSERT_TRUE(ProfileMoveQuestionShows());
  EXPECT_EQ(first_, tab->GetGroup());
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kCancel));
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(first_, tab->GetGroup());
  EXPECT_EQ(contents, tab->GetContents());
  EXPECT_EQ("", ProfileOf(tab));
  EXPECT_EQ(first_, spaces_->GetActiveSpace());
  EXPECT_TRUE(prefs()->GetBoolean(prefs::kAskBeforeProfileMove));

  ClickMoveTo(tab, work_space);
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kMove));
  ASSERT_TRUE(base::test::RunUntil([&] { return ProfileOf(tab) == work; }));
  EXPECT_EQ(work_space, tab->GetGroup());
  EXPECT_EQ(work_space, spaces_->GetActiveSpace());
  EXPECT_EQ("who=work", CookieOf(tab));
  content::NavigationController& history = tab->GetContents()->GetController();
  EXPECT_EQ(2, history.GetEntryCount());
  history.GoBack();
  ASSERT_TRUE(content::WaitForLoadStop(tab->GetContents()));
  EXPECT_EQ(Page("one"), tab->GetContents()->GetLastCommittedURL());
  EXPECT_EQ(work, ProfileOf(tab));
  EXPECT_EQ("who=work", CookieOf(tab));
  // Into a Space of its own profile: no question.
  spaces_->CreateSpace(u"Work 2", u"", {}, work);
  const tab_groups::TabGroupId work2 = *spaces_->GetActiveSpace();
  EXPECT_FALSE(spaces_->AsksBeforeMove({tab}, work2));
}

// "Don't ask again": the move happens, the setting goes off, and after a
// restart Move To moves at once. The Settings row turns it on again.
IN_PROC_BROWSER_TEST_F(KoanProfileMoveBrowserTest, PRE_DontAskAgainLasts) {
  const std::string work = AddProfile(u"Work");
  const tab_groups::TabGroupId work_space = AddSpace(u"Work", work);
  spaces_->SwitchTo(first_);
  tabs::TabInterface* tab = Open(Page("one"));
  ASSERT_TRUE(tab);
  ClickMoveTo(tab, work_space);
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kMoveDontAsk));
  EXPECT_FALSE(prefs()->GetBoolean(prefs::kAskBeforeProfileMove));
  ASSERT_TRUE(base::test::RunUntil([&] { return ProfileOf(tab) == work; }));
  EXPECT_EQ(work_space, tab->GetGroup());
  FlushSession(browser());
}

IN_PROC_BROWSER_TEST_F(KoanProfileMoveBrowserTest, DontAskAgainLasts) {
  EXPECT_FALSE(prefs()->GetBoolean(prefs::kAskBeforeProfileMove));
  const std::string work = AddProfile(u"Again");
  const tab_groups::TabGroupId again = AddSpace(u"Again", work);
  spaces_->SwitchTo(first_);
  tabs::TabInterface* tab = Open(Page("restart"));
  ASSERT_TRUE(tab);
  EXPECT_FALSE(spaces_->AsksBeforeMove({tab}, again));
  ClickMoveTo(tab, again);
  ASSERT_TRUE(base::test::RunUntil([&] { return ProfileOf(tab) == work; }));
  EXPECT_FALSE(GetProfileMoveQuestion());

  // On again (Settings > Tab Management > Profiles): it asks.
  prefs()->SetBoolean(prefs::kAskBeforeProfileMove, true);
  ClickMoveTo(tab, first_);
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kMove));
  ASSERT_TRUE(base::test::RunUntil([&] { return ProfileOf(tab).empty(); }));
}

// A drop on a Space of another profile (after the drag switched to it)
// asks, with the tab back where it was until the answer.
IN_PROC_BROWSER_TEST_F(KoanProfileMoveBrowserTest, DropOnASpaceAsksFirst) {
  const std::string work = AddProfile(u"Work");
  const tab_groups::TabGroupId work_space = AddSpace(u"Work", work);
  spaces_->SwitchTo(first_);
  tabs::TabInterface* tab = Open(Page("dragged"));
  ASSERT_TRUE(tab);
  content::WebContents* contents = tab->GetContents();

  DragAndDrop(tab, work_space);
  ASSERT_TRUE(ProfileMoveQuestionShows());
  EXPECT_EQ(first_, spaces_->GetActiveSpace());
  EXPECT_EQ(first_, tab->GetGroup());
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kCancel));
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(first_, tab->GetGroup());
  EXPECT_EQ(contents, tab->GetContents());
  EXPECT_EQ("", ProfileOf(tab));

  DragAndDrop(tab, work_space);
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kMove));
  ASSERT_TRUE(base::test::RunUntil([&] { return ProfileOf(tab) == work; }));
  EXPECT_EQ(work_space, tab->GetGroup());
  EXPECT_EQ(work_space, spaces_->GetActiveSpace());
  EXPECT_EQ(Page("dragged"), tab->GetContents()->GetLastCommittedURL());
}

// A drop onto a tab of another profile's Space to split with it asks; Move
// makes the split there, the dragged tab in that profile.
IN_PROC_BROWSER_TEST_F(KoanProfileMoveBrowserTest, SplitByDragAsksFirst) {
  const std::string work = AddProfile(u"Work");
  const tab_groups::TabGroupId work_space = AddSpace(u"Work", work);
  tabs::TabInterface* other = Open(Page("other"));
  ASSERT_TRUE(other);
  spaces_->SwitchTo(first_);
  tabs::TabInterface* dragged = Open(Page("dragged"));
  ASSERT_TRUE(dragged);

  DragAndDrop(dragged, work_space, other);
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kCancel));
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(dragged->IsSplit());
  EXPECT_EQ(first_, dragged->GetGroup());
  EXPECT_EQ("", ProfileOf(dragged));

  DragAndDrop(dragged, work_space, other);
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kMove));
  ASSERT_TRUE(base::test::RunUntil([&] { return ProfileOf(dragged) == work; }));
  EXPECT_EQ(work_space, dragged->GetGroup());
  ASSERT_TRUE(dragged->IsSplit());
  EXPECT_EQ(other->GetSplit(), dragged->GetSplit());
}

// A route that would take window.open()'s tab (its opener's profile) to a
// Space of another profile asks; Cancel leaves it in its Space.
IN_PROC_BROWSER_TEST_F(KoanProfileMoveBrowserTest, RouteAsksFirst) {
  const std::string work = AddProfile(u"Work");
  AddSpace(u"Work", work);
  {
    ScopedListPrefUpdate update(prefs(), prefs::kSpaceRoutes);
    base::DictValue route;
    route.Set("reference", "routed=");
    route.Set("match_type", "contains");
    route.Set("space", "Work");
    update->Append(std::move(route));
  }
  spaces_->SwitchTo(first_);
  tabs::TabInterface* opener = Open(Page("opener"));
  ASSERT_TRUE(opener);
  const int count = tab_strip()->count();
  ASSERT_TRUE(content::ExecJs(opener->GetContents(),
                              "window.open('/title1.html?routed=popup');"));
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kCancel));
  ASSERT_EQ(count + 1, tab_strip()->count());
  // The question shows when the tab is inserted, which can be before its
  // navigation starts (the tab is still on about:blank then).
  tabs::TabInterface* popup = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    for (tabs::TabInterface* tab : *tab_strip()) {
      if (tab->GetContents()->GetVisibleURL().query() == "routed=popup") {
        popup = tab;
      }
    }
    return popup != nullptr;
  }));
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(first_, popup->GetGroup());
  EXPECT_EQ("", ProfileOf(popup));
}

// What isn't a user's move never asks: a new tab in a Space of another
// profile is made there, and a tab that lands in such a Space by another
// way (here upstream's group API) is repaired by the next update.
IN_PROC_BROWSER_TEST_F(KoanProfileMoveBrowserTest, NewTabsAndRepairsDontAsk) {
  const std::string work = AddProfile(u"Work");
  const tab_groups::TabGroupId work_space = AddSpace(u"Work", work);
  tabs::TabInterface* in_work = Open(Page("new"));
  ASSERT_TRUE(in_work);
  EXPECT_EQ(work, ProfileOf(in_work));
  EXPECT_FALSE(ProfileMoveQuestionShows());

  spaces_->SwitchTo(first_);
  tabs::TabInterface* tab = Open(Page("repaired"));
  ASSERT_TRUE(tab);
  tab_strip()->AddToExistingGroup({IndexOf(tab)}, work_space);
  ASSERT_TRUE(base::test::RunUntil([&] { return ProfileOf(tab) == work; }));
  EXPECT_FALSE(GetProfileMoveQuestion());
}

// The quick window's Move to a Space of another profile asks over the quick
// window; Cancel keeps the page there.
IN_PROC_BROWSER_TEST_F(KoanProfileMoveBrowserTest, QuickWindowMoveAsksFirst) {
  const std::string work = AddProfile(u"Work");
  const tab_groups::TabGroupId work_space = AddSpace(u"Work", work);
  spaces_->SwitchTo(first_);
  ui_test_utils::BrowserCreatedObserver created;
  ASSERT_TRUE(OpenQuickWindowFromUrlBar(
      browser(), Page("quick"), ui::PAGE_TRANSITION_TYPED, std::string()));
  BrowserWindowInterface* quick = created.Wait();
  ASSERT_TRUE(quick && IsQuickWindow(quick));
  content::WebContents* page =
      quick->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(page));
  KoanQuickWindowController* controller =
      KoanBrowserViewController::From(
          BrowserView::GetBrowserViewForBrowser(quick))
          ->quick_window();
  ASSERT_TRUE(controller);

  controller->MoveToSpace(work_space);
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kCancel));
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(page, quick->GetTabStripModel()->GetActiveWebContents());

  ui_test_utils::BrowserDestroyedObserver closed(quick);
  controller->MoveToSpace(work_space);
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kMove));
  closed.Wait();
  tabs::TabInterface* moved = tab_strip()->GetActiveTab();
  ASSERT_TRUE(moved);
  EXPECT_EQ(work_space, moved->GetGroup());
  EXPECT_EQ(work, ProfileOf(moved));
  ASSERT_TRUE(content::WaitForLoadStop(moved->GetContents()));
  EXPECT_EQ(Page("quick"), moved->GetContents()->GetLastCommittedURL());
}

// Set Profile on a Space with only its empty tab: nothing reopens, so no
// question.
IN_PROC_BROWSER_TEST_F(KoanProfileMoveBrowserTest,
                       SetProfileOfAnEmptySpaceDoesntAsk) {
  const std::string work = AddProfile(u"Work");
  const tab_groups::TabGroupId space = AddSpace(u"Empty", "");
  EXPECT_TRUE(spaces_->TabsReopenedBySetProfile(space, work).empty());
  spaces_->ChangeSpaceProfile(space, work);
  EXPECT_FALSE(ProfileMoveQuestionShows());
  EXPECT_EQ(work, spaces_->GetSpaceContainer(space));
}

// --- Real profiles (kKoanRealProfiles on) ---

// Move To across real profiles asks; Move reopens the tab as a new tab of
// the Space's profile in its place, with its history and that profile's
// cookie, and it survives a discard and reload there (no CHECK). Back to
// the Default Space: the host's again.
IN_PROC_BROWSER_TEST_F(KoanProfileMoveRealBrowserTest,
                       MoveToReopensInTheProfile) {
  spaces_->SwitchTo(office_);
  tabs::TabInterface* in_office = Open(Page("office"));
  ASSERT_TRUE(in_office);
  EXPECT_EQ(work_.get(), ProfileOf(in_office));
  SetCookie(in_office, "who=work");
  spaces_->SwitchTo(first_);
  tabs::TabInterface* tab = Open(Page("one"));
  ASSERT_TRUE(tab);
  SetCookie(tab, "who=host");
  ASSERT_TRUE(content::NavigateToURL(tab->GetContents(), Page("two")));
  const tabs::TabHandle old_tab = tab->GetHandle();

  ClickMoveTo(tab, office_);
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kCancel));
  base::RunLoop().RunUntilIdle();
  ASSERT_EQ(tab, old_tab.Get());
  EXPECT_EQ(profile(), ProfileOf(tab));
  EXPECT_EQ(first_, tab->GetGroup());

  ClickMoveTo(tab, office_);
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kMove));
  ASSERT_TRUE(base::test::RunUntil([&] { return !old_tab.Get(); }));
  tab = tab_strip()->GetActiveTab();
  ASSERT_TRUE(tab);
  EXPECT_EQ(office_, tab->GetGroup());
  EXPECT_EQ(work_.get(), ProfileOf(tab));
  EXPECT_EQ("who=work", CookieOf(tab));
  content::NavigationController& history = tab->GetContents()->GetController();
  EXPECT_EQ(2, history.GetEntryCount());
  EXPECT_EQ(Page("two"), tab->GetContents()->GetLastCommittedURL());
  history.GoBack();
  ASSERT_TRUE(content::WaitForLoadStop(tab->GetContents()));
  EXPECT_EQ(Page("one"), tab->GetContents()->GetLastCommittedURL());
  EXPECT_EQ(work_.get(), ProfileOf(tab));
  history.GoForward();
  ASSERT_TRUE(content::WaitForLoadStop(tab->GetContents()));
  // The next updates leave it.
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(tab, tab_strip()->GetActiveTab());

  // Discarded in the background and shown again: in Work, no CHECK.
  const tabs::TabHandle moved = tab->GetHandle();
  spaces_->SwitchTo(first_);
  UnloadTab(tab->GetContents());
  ASSERT_TRUE(moved.Get());
  EXPECT_EQ(work_.get(), ProfileOf(moved.Get()));
  spaces_->SwitchTo(office_);
  tab_strip()->ActivateTabAt(IndexOf(moved.Get()));
  moved.Get()->GetContents()->GetController().SetNeedsReload();
  moved.Get()->GetContents()->GetController().LoadIfNecessary();
  EXPECT_EQ("who=work", CookieOf(moved.Get()));

  // Back to the Default Space.
  ClickMoveTo(moved.Get(), first_);
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kMove));
  ASSERT_TRUE(base::test::RunUntil([&] { return !moved.Get(); }));
  tab = tab_strip()->GetActiveTab();
  EXPECT_EQ(first_, tab->GetGroup());
  EXPECT_EQ(profile(), ProfileOf(tab));
  EXPECT_EQ("who=host", CookieOf(tab));
}

// Set Profile across real profiles asks, then every tab of the Space
// reopens as a new tab in its place: same index, Space, selection, pinned
// state, folder and split, with its history.
IN_PROC_BROWSER_TEST_F(KoanProfileMoveRealBrowserTest,
                       SetProfileKeepsPinnedFolderAndSplit) {
  spaces_->CreateSpace(u"Later", u"", {});
  ASSERT_TRUE(WaitForSpaceCount(browser(), 3));
  const tab_groups::TabGroupId space = *spaces_->GetActiveSpace();
  tabs::TabInterface* pinned = Open(Page("pinned"));
  tabs::TabInterface* in_folder = Open(Page("folder"));
  tabs::TabInterface* left = Open(Page("left"));
  tabs::TabInterface* right = Open(Page("right"));
  tabs::TabInterface* with_history = Open(Page("one"));
  ASSERT_TRUE(pinned && in_folder && left && right && with_history);
  ASSERT_TRUE(content::NavigateToURL(with_history->GetContents(), Page("two")));
  GetPinnedTabs(browser())->PinInSpace(pinned);
  ASSERT_TRUE(IsPinnedInSpace(pinned));
  KoanFolderController* folders =
      KoanBrowserViewController::From(
          BrowserView::GetBrowserViewForBrowser(browser()))
          ->folders();
  const int folder = folders->CreateFolder({in_folder}, /*parent=*/0, space,
                                           u"Folder", /*rename=*/false);
  ASSERT_NE(0, folder);
  tab_strip()->ActivateTabAt(IndexOf(right));
  tab_strip()->AddToNewSplit(
      {IndexOf(left)},
      split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kTabContextMenu);
  ASSERT_TRUE(left->IsSplit() && right->IsSplit());
  const split_tabs::SplitTabId split = *left->GetSplit();
  tab_strip()->ActivateTabAt(IndexOf(with_history));
  base::RunLoop().RunUntilIdle();
  std::vector<tabs::TabHandle> before;
  std::vector<int> indices;
  for (tabs::TabInterface* tab :
       {pinned, in_folder, left, right, with_history}) {
    before.push_back(tab->GetHandle());
    indices.push_back(IndexOf(tab));
  }
  EXPECT_EQ(5u, spaces_->TabsReopenedBySetProfile(space, work_dir_).size());

  spaces_->ChangeSpaceProfile(space, work_dir_);
  ASSERT_TRUE(ProfileMoveQuestionShows());
  EXPECT_EQ("", spaces_->GetSpaceProfile(space));
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kMove));
  EXPECT_EQ(work_dir_, spaces_->GetSpaceProfile(space));
  std::vector<tabs::TabInterface*> after;
  for (int index : indices) {
    tabs::TabInterface* tab = tab_strip()->GetTabAtIndex(index);
    ASSERT_TRUE(tab);
    EXPECT_EQ(work_.get(), ProfileOf(tab)) << index;
    EXPECT_EQ(space, tab->GetGroup()) << index;
    after.push_back(tab);
  }
  // New tabs: the old ones are gone.
  for (size_t i = 0; i < before.size(); ++i) {
    EXPECT_FALSE(before[i].Get()) << i;
  }
  EXPECT_EQ(after[4], tab_strip()->GetActiveTab());
  EXPECT_TRUE(IsPinnedInSpace(after[0]));
  EXPECT_EQ(folder, folders->GetFolderOf(after[1]));
  ASSERT_TRUE(after[2]->IsSplit() && after[3]->IsSplit());
  EXPECT_EQ(split, *after[2]->GetSplit());
  EXPECT_EQ(split, *after[3]->GetSplit());
  EXPECT_EQ(2, after[4]->GetContents()->GetController().GetEntryCount());
  ASSERT_TRUE(content::WaitForLoadStop(after[4]->GetContents()));
  EXPECT_EQ(Page("two"), after[4]->GetContents()->GetLastCommittedURL());

  // Settled: still in place, nothing reopened again.
  base::RunLoop().RunUntilIdle();
  for (size_t i = 0; i < after.size(); ++i) {
    EXPECT_EQ(after[i], tab_strip()->GetTabAtIndex(indices[i])) << i;
  }
  EXPECT_TRUE(IsPinnedInSpace(after[0]));
  EXPECT_EQ(folder, folders->GetFolderOf(after[1]));
}

// A drop on the Office Space asks; Move takes the tab across profiles.
IN_PROC_BROWSER_TEST_F(KoanProfileMoveRealBrowserTest, DropAcrossProfiles) {
  tabs::TabInterface* tab = Open(Page("dragged"));
  ASSERT_TRUE(tab);
  const tabs::TabHandle old_tab = tab->GetHandle();
  DragAndDrop(tab, office_);
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kCancel));
  base::RunLoop().RunUntilIdle();
  ASSERT_EQ(tab, old_tab.Get());
  EXPECT_EQ(first_, tab->GetGroup());

  DragAndDrop(tab, office_);
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kMove));
  tabs::TabInterface* moved = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    for (tabs::TabInterface* each : *tab_strip()) {
      if (each->GetGroup() == office_ &&
          each->GetContents()->GetVisibleURL() == Page("dragged") &&
          ProfileOf(each) == work_) {
        moved = each;
      }
    }
    return moved != nullptr;
  }));
  EXPECT_FALSE(old_tab.Get());
  EXPECT_EQ(moved, tab_strip()->GetActiveTab());
}

// A host tab that lands in Office by another way than a user's move (here
// upstream's group API) is repaired across profiles by the next update,
// without asking; a new tab of Office is Work's at once.
IN_PROC_BROWSER_TEST_F(KoanProfileMoveRealBrowserTest,
                       RepairsAcrossProfilesDontAsk) {
  tabs::TabInterface* tab = Open(Page("repaired"));
  ASSERT_TRUE(tab);
  const tabs::TabHandle old_tab = tab->GetHandle();
  tab_strip()->AddToExistingGroup({IndexOf(tab)}, office_);
  ASSERT_TRUE(base::test::RunUntil([&] { return !old_tab.Get(); }));
  tabs::TabInterface* repaired = nullptr;
  for (tabs::TabInterface* each : *tab_strip()) {
    if (each->GetContents()->GetVisibleURL() == Page("repaired")) {
      repaired = each;
    }
  }
  ASSERT_TRUE(repaired);
  EXPECT_EQ(office_, repaired->GetGroup());
  EXPECT_EQ(work_.get(), ProfileOf(repaired));
  EXPECT_FALSE(GetProfileMoveQuestion());

  spaces_->SwitchTo(office_);
  tabs::TabInterface* fresh = Open(Page("fresh"));
  ASSERT_TRUE(fresh);
  EXPECT_EQ(work_.get(), ProfileOf(fresh));
  EXPECT_FALSE(ProfileMoveQuestionShows());
}

// The quick window's page (the profile of the most recent Space, here
// Office's Work) moved to the Default Space: asks, then reopens in the host.
IN_PROC_BROWSER_TEST_F(KoanProfileMoveRealBrowserTest,
                       QuickWindowMoveAcrossProfiles) {
  spaces_->SwitchTo(office_);
  ui_test_utils::BrowserCreatedObserver created;
  ASSERT_TRUE(OpenQuickWindowFromUrlBar(
      browser(), Page("quick"), ui::PAGE_TRANSITION_TYPED, std::string()));
  BrowserWindowInterface* quick = created.Wait();
  ASSERT_TRUE(quick && IsQuickWindow(quick));
  content::WebContents* page =
      quick->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(page));
  ASSERT_EQ(work_.get(),
            Profile::FromBrowserContext(page->GetBrowserContext()));
  KoanQuickWindowController* controller =
      KoanBrowserViewController::From(
          BrowserView::GetBrowserViewForBrowser(quick))
          ->quick_window();
  ASSERT_TRUE(controller);

  ui_test_utils::BrowserDestroyedObserver closed(quick);
  controller->MoveToSpace(first_);
  ASSERT_TRUE(AnswerProfileMoveQuestion(ProfileMoveAnswer::kMove));
  closed.Wait();
  tabs::TabInterface* moved = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    tabs::TabInterface* active = tab_strip()->GetActiveTab();
    if (active && active->GetGroup() == first_ &&
        ProfileOf(active) == profile()) {
      moved = active;
    }
    return moved != nullptr;
  }));
  ASSERT_TRUE(content::WaitForLoadStop(moved->GetContents()));
  EXPECT_EQ(Page("quick"), moved->GetContents()->GetLastCommittedURL());
}

}  // namespace koan
