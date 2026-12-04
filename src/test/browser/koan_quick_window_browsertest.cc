// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// Arc's Little Arc (#472, .agents/notes/upstream/quick-window.md): with "Links
// from other apps open in: a quick window", a link from another app that no
// Space route takes opens in a quick window (a popup kept out of session
// restore), the main window unchanged; Move to Space takes the same page to
// the Space. The links come in as on Linux, through the process singleton
// (StartupBrowserCreator::ProcessCommandLineAlreadyRunning()), which ends in
// the same StartupBrowserCreatorImpl::OpenTabsInBrowser() hook as macOS's
// application:openURLs:.

#include <optional>
#include <string>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/test/run_until.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_init_state.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/startup/startup_browser_creator.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/location_bar/location_icon_view.h"
#include "chrome/browser/ui/views/omnibox/omnibox_view_views.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_browser_view_hooks.h"
#include "koan/browser/ui/views/koan_content_card.h"
#include "koan/browser/ui/views/koan_quick_window.h"
#include "koan/browser/ui/views/koan_quick_window_controller.h"
#include "koan/browser/ui/views/koan_url_bar.h"
#include "koan/browser/ui/views/koan_url_bar_controller.h"
#include "koan/browser/ui/views/koan_window_controls.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/hit_test.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/color/color_provider.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/test/views_test_utils.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace koan {

namespace {

class KoanQuickWindowBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
    ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  }

 protected:
  Profile* profile() { return browser()->GetProfile(); }
  TabStripModel* tabs() { return browser()->GetTabStripModel(); }

  void ChooseQuickWindow() {
    profile()->GetPrefs()->SetString(prefs::kExternalLinksOpenIn,
                                     prefs::kExternalLinksInQuickWindow);
  }

  // `url` from another app, as Linux's `koan <url>` while Koan runs.
  void OpenFromOtherApp(const GURL& url) {
    base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
    command_line.AppendArg(url.spec());
    StartupBrowserCreator::ProcessCommandLineAlreadyRunning(
        command_line, base::FilePath(),
        {profile()->GetPath(), StartupProfileMode::kBrowserWindow});
  }

  size_t WindowCount() {
    return ProfileBrowserCollection::GetForProfile(profile())->GetSize();
  }

  // The profile's quick window, or null.
  BrowserWindowInterface* FindQuickWindow() {
    BrowserWindowInterface* found = nullptr;
    ProfileBrowserCollection::GetForProfile(profile())->ForEach(
        [&](BrowserWindowInterface* browser) {
          if (IsQuickWindow(browser)) {
            found = browser;
            return false;
          }
          return true;
        });
    return found;
  }

  GURL PageUrl() { return embedded_test_server()->GetURL("/title1.html"); }
};

// The default: the link opens as a tab, as before (Space routing).
IN_PROC_BROWSER_TEST_F(KoanQuickWindowBrowserTest, DefaultOpensInSpace) {
  const int count = tabs()->count();
  OpenFromOtherApp(PageUrl());
  EXPECT_EQ(tabs()->count(), count + 1);
  EXPECT_EQ(WindowCount(), 1u);
  EXPECT_FALSE(FindQuickWindow());
}

IN_PROC_BROWSER_TEST_F(KoanQuickWindowBrowserTest, OpensInQuickWindow) {
  ChooseQuickWindow();
  const int count = tabs()->count();
  content::WebContents* active = tabs()->GetActiveWebContents();
  ui_test_utils::BrowserCreatedObserver created;
  OpenFromOtherApp(PageUrl());
  BrowserWindowInterface* quick = created.Wait();
  ASSERT_TRUE(quick);
  EXPECT_TRUE(IsQuickWindow(quick));
  EXPECT_EQ(quick->GetType(), BrowserWindowInterface::TYPE_POPUP);
  // Not restored after a restart.
  EXPECT_TRUE(BrowserInitState::From(quick)->omit_from_session_restore());
  ASSERT_EQ(quick->GetTabStripModel()->count(), 1);
  EXPECT_EQ(quick->GetTabStripModel()->GetActiveWebContents()->GetVisibleURL(),
            PageUrl());
  // The main window shows what it showed.
  EXPECT_EQ(tabs()->count(), count);
  EXPECT_EQ(tabs()->GetActiveWebContents(), active);
  // Not a Spaces window.
  EXPECT_FALSE(GetSpaces(quick) && GetSpaces(quick)->IsEnabled());
}

// A route still wins: the link goes to the Space, not to a quick window.
IN_PROC_BROWSER_TEST_F(KoanQuickWindowBrowserTest, RouteWins) {
  ChooseQuickWindow();
  {
    ScopedListPrefUpdate update(profile()->GetPrefs(), prefs::kSpaceRoutes);
    base::DictValue route;
    route.Set("reference", PageUrl().host());
    route.Set("match_type", "contains");
    // "Most recent space".
    route.Set("space", "");
    update->Append(std::move(route));
  }
  const int count = tabs()->count();
  OpenFromOtherApp(PageUrl());
  EXPECT_EQ(tabs()->count(), count + 1);
  EXPECT_FALSE(FindQuickWindow());
}

// Only web pages: anything else opens as before.
IN_PROC_BROWSER_TEST_F(KoanQuickWindowBrowserTest, OnlyWebPages) {
  ChooseQuickWindow();
  const int count = tabs()->count();
  OpenFromOtherApp(GURL("data:text/html,<title>Data</title>"));
  EXPECT_EQ(tabs()->count(), count + 1);
  EXPECT_FALSE(FindQuickWindow());
}

// Move to Space: the same page (no reload, its state kept) becomes a tab of
// the Space, and the quick window closes.
IN_PROC_BROWSER_TEST_F(KoanQuickWindowBrowserTest, MoveToSpaceKeepsThePage) {
  ChooseQuickWindow();
  ui_test_utils::BrowserCreatedObserver created;
  OpenFromOtherApp(PageUrl());
  BrowserWindowInterface* quick = created.Wait();
  ASSERT_TRUE(quick);
  content::WebContents* page =
      quick->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(page));
  // State only the live page has.
  ASSERT_TRUE(content::ExecJs(page, "window.koanState = 42;"));
  const std::optional<tab_groups::TabGroupId> space =
      GetSpaces(browser())->GetActiveSpace();
  ASSERT_TRUE(space);

  KoanBrowserViewController* controller = KoanBrowserViewController::From(
      BrowserView::GetBrowserViewForBrowser(quick));
  ASSERT_TRUE(controller && controller->quick_window());
  ui_test_utils::BrowserDestroyedObserver closed(quick);
  controller->quick_window()->MoveToSpace(space);
  closed.Wait();

  EXPECT_EQ(tabs()->GetActiveWebContents(), page);
  EXPECT_EQ(tabs()->GetTabGroupForTab(tabs()->active_index()), space);
  EXPECT_EQ(content::EvalJs(page, "window.koanState"), 42);
  EXPECT_EQ(WindowCount(), 1u);
}

// The page opens in the profile (#318) of the most recent Space.
IN_PROC_BROWSER_TEST_F(KoanQuickWindowBrowserTest, TakesTheSpacesProfile) {
  ChooseQuickWindow();
  std::string container;
  {
    ScopedListPrefUpdate update(profile()->GetPrefs(), prefs::kUserContainers);
    std::optional<containers::UserContainer> added =
        containers::AddUserContainer(update.Get(), u"Work");
    ASSERT_TRUE(added);
    container = containers::Serialize(added->id);
  }
  KoanWorkspaceController* spaces = GetSpaces(browser());
  spaces->SetSpaceContainer(*spaces->GetActiveSpace(), container);

  ui_test_utils::BrowserCreatedObserver created;
  OpenFromOtherApp(PageUrl());
  BrowserWindowInterface* quick = created.Wait();
  ASSERT_TRUE(quick);
  const std::optional<containers::ContainerId> id = containers::ContainerOf(
      quick->GetTabStripModel()->GetActiveWebContents());
  ASSERT_TRUE(id);
  EXPECT_EQ(containers::Serialize(*id), container);
}

// The look (the review of #524): one row drawn by Koan, no title bar, one
// close, the page as a card below the row.
IN_PROC_BROWSER_TEST_F(KoanQuickWindowBrowserTest, OneRowDrawnByKoan) {
  ChooseQuickWindow();
  ui_test_utils::BrowserCreatedObserver created;
  OpenFromOtherApp(PageUrl());
  BrowserWindowInterface* quick = created.Wait();
  ASSERT_TRUE(quick);
  BrowserView* view = BrowserView::GetBrowserViewForBrowser(quick);
  BrowserView* main_view = BrowserView::GetBrowserViewForBrowser(browser());
  KoanBrowserViewController* controller = KoanBrowserViewController::From(view);
  ASSERT_TRUE(controller && controller->quick_window());
  views::test::RunScheduledLayout(view->GetWidget());

  // No title bar: no title, no icon (the frame's hooks).
  EXPECT_TRUE(OwnsWindowTopRow(view));
  EXPECT_FALSE(OwnsWindowTopRow(main_view));
  EXPECT_FALSE(view->ShouldShowWindowTitle());
  EXPECT_FALSE(view->ShouldShowWindowIcon());
#if BUILDFLAG(IS_LINUX)
  // None of the frame's caption buttons: Koan's Close is the only one.
  EXPECT_TRUE(GetCaptionButtonAreaSize(view).IsEmpty());
#endif

  // The row: upstream's popup toolbar, in the window's colour, the address
  // ending where Koan's buttons start.
  ToolbarView* toolbar = view->toolbar();
  ASSERT_TRUE(toolbar && toolbar->GetVisible());
  LocationBarView* location_bar = toolbar->location_bar_view();
  ASSERT_TRUE(location_bar);
  views::Widget* buttons = controller->quick_window()->buttons_widget();
  ASSERT_TRUE(buttons && buttons->IsVisible());
#if BUILDFLAG(IS_MAC)
  // Move to Space; the red traffic light is the close.
  EXPECT_EQ(buttons->GetContentsView()->children().size(), 1u);
#else
  // Move to Space and Close.
  EXPECT_EQ(buttons->GetContentsView()->children().size(), 2u);
#endif
  const int buttons_width =
      buttons->GetContentsView()->GetPreferredSize().width();
  EXPECT_EQ(toolbar->GetInsets().right(), buttons_width);
  EXPECT_LE(location_bar->bounds().right(), toolbar->width() - buttons_width);
  EXPECT_EQ(buttons->GetWindowBoundsInScreen().right(),
            toolbar->GetBoundsInScreen().right());
  EXPECT_EQ(AdjustLocationBarBackground(location_bar, SK_ColorRED),
            location_bar->GetColorProvider()->GetColor(kColorToolbar));

  // The row is the window's caption: its read-only address drags the window,
  // its security chip doesn't, and the page is client area.
  views::View* frame = view->parent();
  gfx::Point address =
      location_bar->omnibox_view()->GetLocalBounds().CenterPoint();
  views::View::ConvertPointToTarget(location_bar->omnibox_view(), frame,
                                    &address);
  EXPECT_TRUE(IsWindowCaptionAt(view, address));
  EXPECT_EQ(view->NonClientHitTest(address), HTCAPTION);
  gfx::Point chip =
      location_bar->location_icon_view()->GetLocalBounds().CenterPoint();
  views::View::ConvertPointToTarget(location_bar->location_icon_view(), frame,
                                    &chip);
  EXPECT_FALSE(IsWindowCaptionAt(view, chip));
  gfx::Point page = view->multi_contents_view()->GetLocalBounds().CenterPoint();
  views::View::ConvertPointToTarget(view->multi_contents_view(), frame, &page);
  EXPECT_FALSE(IsWindowCaptionAt(view, page));
  EXPECT_EQ(view->NonClientHitTest(page), HTCLIENT);
  // The main window's toolbar is no caption of Koan's.
  EXPECT_FALSE(IsWindowCaptionAt(main_view, address));

  // The page is the content card: inset and rounded, but none of the rest of
  // Koan's window layout (compact mode, the sidebar).
  EXPECT_TRUE(DrawsContentCard(view));
  EXPECT_FALSE(UseContentCard(view));
  EXPECT_EQ(ContentCardInsets(view),
            gfx::Insets::TLBR(0, kContentCardMargin, kContentCardMargin,
                              kContentCardMargin));
  EXPECT_EQ(ActiveContentsRadii(view, gfx::RoundedCornersF()),
            gfx::RoundedCornersF(ContentCardCornerRadius()));
}

// Esc closes it.
IN_PROC_BROWSER_TEST_F(KoanQuickWindowBrowserTest, EscCloses) {
  ChooseQuickWindow();
  ui_test_utils::BrowserCreatedObserver created;
  OpenFromOtherApp(PageUrl());
  BrowserWindowInterface* quick = created.Wait();
  ASSERT_TRUE(quick);
  KoanBrowserViewController* controller = KoanBrowserViewController::From(
      BrowserView::GetBrowserViewForBrowser(quick));
  ASSERT_TRUE(controller && controller->quick_window());
  ui_test_utils::BrowserDestroyedObserver closed(quick);
  EXPECT_TRUE(controller->quick_window()->AcceleratorPressed(
      ui::Accelerator(ui::VKEY_ESCAPE, ui::EF_NONE)));
  closed.Wait();
  EXPECT_EQ(WindowCount(), 1u);
}

// Mac test, bug 1: a background tab the quick window's page opens (Cmd-click)
// goes to the main window without bringing it to the front; a foreground one
// still shows it, and a normal window's own background tabs are upstream's.
IN_PROC_BROWSER_TEST_F(KoanQuickWindowBrowserTest,
                       BackgroundTabLeavesQuickWindowInFront) {
  ChooseQuickWindow();
  ui_test_utils::BrowserCreatedObserver created;
  OpenFromOtherApp(PageUrl());
  BrowserWindowInterface* quick = created.Wait();
  ASSERT_TRUE(quick);
  ASSERT_TRUE(browser()->GetWindow()->IsVisible());

  // As Navigate() has them for a user's Cmd-click, once the main window is
  // its target (OpenURLFromTab()'s kShowWindow).
  const auto params_for = [&](WindowOpenDisposition disposition) {
    NavigateParams params(quick, PageUrl(), ui::PAGE_TRANSITION_LINK);
    params.disposition = disposition;
    params.window_action = NavigateParams::WindowAction::kShowWindow;
    params.browser = browser();
    return params;
  };
  NavigateParams background =
      params_for(WindowOpenDisposition::kNewBackgroundTab);
  MaybeKeepQuickWindowInFront(quick, background);
  EXPECT_EQ(background.window_action, NavigateParams::WindowAction::kNoAction);

  NavigateParams foreground =
      params_for(WindowOpenDisposition::kNewForegroundTab);
  MaybeKeepQuickWindowInFront(quick, foreground);
  EXPECT_EQ(foreground.window_action,
            NavigateParams::WindowAction::kShowWindow);

  NavigateParams from_normal =
      params_for(WindowOpenDisposition::kNewBackgroundTab);
  MaybeKeepQuickWindowInFront(browser(), from_normal);
  EXPECT_EQ(from_normal.window_action,
            NavigateParams::WindowAction::kShowWindow);

  // The whole way: the tab lands in the main window, in the background, and
  // the quick window keeps its page.
  const int count = tabs()->count();
  content::WebContents* active = tabs()->GetActiveWebContents();
  NavigateParams click(quick, PageUrl(), ui::PAGE_TRANSITION_LINK);
  click.disposition = WindowOpenDisposition::kNewBackgroundTab;
  click.window_action = NavigateParams::WindowAction::kShowWindow;
  click.user_gesture = true;
  Navigate(&click);
  EXPECT_EQ(click.browser, browser());
  EXPECT_EQ(click.window_action, NavigateParams::WindowAction::kNoAction);
  EXPECT_EQ(tabs()->count(), count + 1);
  EXPECT_EQ(tabs()->GetActiveWebContents(), active);
  EXPECT_EQ(quick->GetTabStripModel()->count(), 1);
}

// Mac test, bug 2: New Quick Window's pick opens the quick window after the
// URL bar has closed, so the bar's closing (which gives the focus back to the
// main window's page) can't put the main window over it.
IN_PROC_BROWSER_TEST_F(KoanQuickWindowBrowserTest,
                       UrlBarPickOpensAfterTheBarCloses) {
  KoanBrowserViewController* controller = KoanBrowserViewController::From(
      BrowserView::GetBrowserViewForBrowser(browser()));
  ASSERT_TRUE(controller);
  const int count = tabs()->count();
  ASSERT_TRUE(OpenEmptyQuickWindow(profile()));
  ui_test_utils::BrowserCreatedObserver created;
  ASSERT_TRUE(MaybeOpenOmniboxMatchInGlance(
      browser(), PageUrl(), ui::PAGE_TRANSITION_TYPED,
      WindowOpenDisposition::kCurrentTab, std::string()));
  // Not yet: the omnibox is still running the match.
  EXPECT_FALSE(FindQuickWindow());
  BrowserWindowInterface* quick = created.Wait();
  ASSERT_TRUE(quick);
  EXPECT_TRUE(IsQuickWindow(quick));
  EXPECT_FALSE(controller->url_bar()->is_open());
  EXPECT_EQ(quick->GetTabStripModel()->GetActiveWebContents()->GetVisibleURL(),
            PageUrl());
  EXPECT_EQ(tabs()->count(), count);
}

#if BUILDFLAG(IS_MAC)
// Mac test, bug 3: Shift+Cmd+W (Close Window) closes it, as in Zen. Upstream
// hides that menu item for a window without tabs.
IN_PROC_BROWSER_TEST_F(KoanQuickWindowBrowserTest, CloseWindowKeyCloses) {
  ChooseQuickWindow();
  ui_test_utils::BrowserCreatedObserver created;
  OpenFromOtherApp(PageUrl());
  BrowserWindowInterface* quick = created.Wait();
  ASSERT_TRUE(quick);
  BrowserView* view = BrowserView::GetBrowserViewForBrowser(quick);
  KoanBrowserViewController* controller = KoanBrowserViewController::From(view);
  ASSERT_TRUE(controller && controller->quick_window());
  const ui::Accelerator close_window(ui::VKEY_W,
                                     ui::EF_COMMAND_DOWN | ui::EF_SHIFT_DOWN);
  EXPECT_TRUE(view->GetFocusManager()->IsAcceleratorRegistered(close_window));
  ui_test_utils::BrowserDestroyedObserver closed(quick);
  EXPECT_TRUE(view->GetFocusManager()->ProcessAccelerator(close_window));
  closed.Wait();
  EXPECT_EQ(WindowCount(), 1u);
}
#endif

}  // namespace

}  // namespace koan
