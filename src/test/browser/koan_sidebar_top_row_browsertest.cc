// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// The sidebar's top row and URL pill (single toolbar), through the window's
// own hit test: the back / forward / reload buttons were window caption, so
// on macOS a real click dragged the window and never reached them (UI
// DevTools' synthetic clicks skip the hit test, so the e2e passed). Also
// guards the upstream behaviour the fix relies on:
// VerticalTabStripRegionView::IsPositionInWindowCaption() asking
// koan::IsSidebarClientArea() before its top row's own test.

#include <memory>
#include <string>

#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/test/run_until.h"
#include "build/build_config.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/omnibox/omnibox_view_views.h"
#include "chrome/browser/ui/views/page_info/page_info_bubble_view.h"
#include "chrome/browser/ui/views/page_info/page_info_view_factory.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/test/browser_test.h"
#include "koan/browser/ui/views/koan_sidebar_nav_view.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "ui/base/hit_test.h"
#include "ui/gfx/geometry/point.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/test/views_test_utils.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"
#include "url/gurl.h"

#if BUILDFLAG(IS_LINUX)
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/ui/toolbar/app_menu_model.h"
#include "chrome/browser/ui/views/toolbar/app_menu.h"
#include "koan/browser/ui/views/koan_app_menu_button.h"
#include "koan/browser/ui/views/koan_compact_mode.h"
#include "koan/browser/ui/views/koan_sidebar_header.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/controls/menu/menu_item_view.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/controls/menu/menu_scroll_view_container.h"
#include "ui/views/controls/menu/submenu_view.h"
#endif

namespace koan {

namespace {

template <typename T>
T* FindView(views::View* root) {
  if (T* view = views::AsViewClass<T>(root)) {
    return view;
  }
  for (views::View* child : root->children()) {
    if (T* found = FindView<T>(child)) {
      return found;
    }
  }
  return nullptr;
}

// `view` and its ancestors, innermost first, with their bounds in the
// widget: what took the event, for the failure message.
std::string Describe(const views::View* view) {
  std::string out;
  for (; view; view = view->parent()) {
    base::StrAppend(
        &out, {out.empty() ? "" : " < ", std::string(view->GetClassName()), " ",
               view->ConvertRectToWidget(view->GetLocalBounds()).ToString()});
  }
  return out.empty() ? "(none)" : out;
}

bool IsOnScreen(const views::View* view) {
  return view && view->IsDrawn() && !view->GetVisibleBounds().IsEmpty();
}

// A web page, for page info's full panel (Chromium's own pages get its
// one-line InternalPageInfoBubbleView).
std::unique_ptr<net::test_server::HttpResponse> ServePage(
    const net::test_server::HttpRequest& request) {
  auto response = std::make_unique<net::test_server::BasicHttpResponse>();
  response->set_content_type("text/html");
  response->set_content("<title>Page</title>");
  return response;
}

bool IsSitePanel(views::Widget* bubble) {
  return bubble && bubble->widget_delegate() &&
         views::IsViewClass<PageInfoBubbleView>(
             bubble->widget_delegate()->GetContentsView());
}

class KoanSidebarTopRowBrowserTest : public InProcessBrowserTest {
 protected:
  views::Widget* widget() {
    return BrowserView::GetBrowserViewForBrowser(browser())->GetWidget();
  }

  template <typename T>
  T* WaitForView() {
    T* view = nullptr;
    const bool shown = base::test::RunUntil([&] {
      view = FindView<T>(widget()->GetRootView());
      return IsOnScreen(view);
    });
    views::test::RunScheduledLayout(widget());
    return shown ? view : nullptr;
  }

  // The bubble anchored at `anchor`, if one is open.
  views::Widget* BubbleAt(views::View* anchor) {
    for (views::Widget* bubble :
         views::Widget::GetAllOwnedWidgets(widget()->GetNativeView())) {
      views::BubbleDialogDelegate* delegate =
          bubble->widget_delegate()
              ? bubble->widget_delegate()->AsBubbleDialogDelegate()
              : nullptr;
      if (delegate && delegate->GetAnchorView() == anchor &&
          !bubble->IsClosed()) {
        return bubble;
      }
    }
    return nullptr;
  }
};

}  // namespace

// Each of back, forward and reload is client area at its centre, and the
// view a click there goes to is the button. On a page: on the empty tab
// Koan's URL bar floats, and its backdrop rightly takes a click anywhere
// (it closes the bar).
IN_PROC_BROWSER_TEST_F(KoanSidebarTopRowBrowserTest, NavButtonsAreClientArea) {
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL("chrome://version/")));
  KoanSidebarNavButtons* row = WaitForView<KoanSidebarNavButtons>();
  ASSERT_TRUE(row);
  // Back, forward and reload; on Linux after Zen's app menu button.
  ASSERT_EQ(row->children().size(), BUILDFLAG(IS_LINUX) ? 4u : 3u);
  for (views::View* button : row->children()) {
    ASSERT_TRUE(IsOnScreen(button));
    gfx::Point centre = button->GetLocalBounds().CenterPoint();
    views::View::ConvertPointToWidget(button, &centre);
    // What NativeWidgetMacNSWindowHost::GetHitTestResult() asks first: a
    // caption answer there makes AppKit drag the window.
    EXPECT_EQ(widget()->GetNonClientComponent(centre), HTCLIENT)
        << button->GetViewAccessibility().GetCachedName();
    views::View* target =
        widget()->GetRootView()->GetEventHandlerForPoint(centre);
    EXPECT_TRUE(target && button->Contains(target))
        << button->GetViewAccessibility().GetCachedName() << " at "
        << centre.ToString() << ": " << Describe(button)
        << "; the event went to " << Describe(target);
  }
}

// Zen's site data button (the sliders) is in the pill on a page; pressing it
// opens the site panel (page info) at it, and pressing it again closes the
// panel, as Zen's toggles its site data panel (#701). The panel's Extensions
// row (there whether or not an extension can reach the site) opens
// Chromium's extensions menu at the button, which the button closes too.
IN_PROC_BROWSER_TEST_F(KoanSidebarTopRowBrowserTest,
                       SiteDataButtonTogglesSitePanel) {
  embedded_test_server()->RegisterRequestHandler(
      base::BindRepeating(&ServePage));
  ASSERT_TRUE(embedded_test_server()->Start());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/page")));
  KoanSidebarNavView* nav = WaitForView<KoanSidebarNavView>();
  ASSERT_TRUE(nav);
  views::Button* button = nav->site_data_button();
  ASSERT_TRUE(button);
  ASSERT_TRUE(base::test::RunUntil([&] { return IsOnScreen(button); }));

  views::test::ButtonTestApi(button).NotifyDefaultMouseClick();
  ASSERT_TRUE(
      base::test::RunUntil([&] { return IsSitePanel(BubbleAt(button)); }));
  views::test::ButtonTestApi(button).NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil([&] { return !BubbleAt(button); }));

  views::test::ButtonTestApi(button).NotifyDefaultMouseClick();
  views::Widget* panel = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    panel = BubbleAt(button);
    return IsSitePanel(panel);
  }));
  views::Button* extensions_row = views::AsViewClass<
      views::Button>(panel->GetRootView()->GetViewByID(
      PageInfoViewFactory::VIEW_ID_PAGE_INFO_LINK_OR_BUTTON_SEE_EXTENSIONS));
  ASSERT_TRUE(extensions_row);
  views::test::ButtonTestApi(extensions_row).NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil([&] {
    views::Widget* bubble = BubbleAt(button);
    return bubble && !IsSitePanel(bubble);
  }));

  views::test::ButtonTestApi(button).NotifyDefaultMouseClick();
  EXPECT_TRUE(base::test::RunUntil([&] { return !BubbleAt(button); }));
}

// Zen's identity box (the favicon) toggles the site panel too, as Firefox's
// identity popup closes when its icon is clicked again (#706). One panel at a
// time: a press on the other pill button closes the open panel and opens
// that button's. The Extensions row's menu takes the favicon panel's place,
// and the favicon closes it.
IN_PROC_BROWSER_TEST_F(KoanSidebarTopRowBrowserTest,
                       SiteButtonTogglesSitePanel) {
  embedded_test_server()->RegisterRequestHandler(
      base::BindRepeating(&ServePage));
  ASSERT_TRUE(embedded_test_server()->Start());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/page")));
  KoanSidebarNavView* nav = WaitForView<KoanSidebarNavView>();
  ASSERT_TRUE(nav);
  views::Button* site = nav->site_button();
  views::Button* sliders = nav->site_data_button();
  ASSERT_TRUE(site);
  ASSERT_TRUE(sliders);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return IsOnScreen(site) && IsOnScreen(sliders); }));

  // A second press closes the panel.
  views::test::ButtonTestApi(site).NotifyDefaultMouseClick();
  ASSERT_TRUE(
      base::test::RunUntil([&] { return IsSitePanel(BubbleAt(site)); }));
  views::test::ButtonTestApi(site).NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil([&] { return !BubbleAt(site); }));

  // The favicon's panel, then the sliders: the sliders' panel replaces it,
  // and the reverse.
  views::test::ButtonTestApi(site).NotifyDefaultMouseClick();
  ASSERT_TRUE(
      base::test::RunUntil([&] { return IsSitePanel(BubbleAt(site)); }));
  views::test::ButtonTestApi(sliders).NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !BubbleAt(site) && IsSitePanel(BubbleAt(sliders)); }));
  views::test::ButtonTestApi(site).NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return IsSitePanel(BubbleAt(site)) && !BubbleAt(sliders); }));

  // The Extensions row's menu, at the favicon; a press on it closes the
  // menu.
  views::Widget* panel = BubbleAt(site);
  ASSERT_TRUE(panel);
  views::Button* extensions_row = views::AsViewClass<
      views::Button>(panel->GetRootView()->GetViewByID(
      PageInfoViewFactory::VIEW_ID_PAGE_INFO_LINK_OR_BUTTON_SEE_EXTENSIONS));
  ASSERT_TRUE(extensions_row);
  views::test::ButtonTestApi(extensions_row).NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil([&] {
    views::Widget* bubble = BubbleAt(site);
    return bubble && !IsSitePanel(bubble);
  }));
  views::test::ButtonTestApi(site).NotifyDefaultMouseClick();
  EXPECT_TRUE(base::test::RunUntil([&] { return !BubbleAt(site); }));
}

// On an empty tab the identity box is the magnifier: a click edits the
// address (on the release, as the pill) and opens no panel.
IN_PROC_BROWSER_TEST_F(KoanSidebarTopRowBrowserTest,
                       SiteButtonOnEmptyTabFocusesAddress) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("about:blank")));
  KoanSidebarNavView* nav = WaitForView<KoanSidebarNavView>();
  ASSERT_TRUE(nav);
  views::Button* site = nav->site_button();
  ASSERT_TRUE(site);
  ASSERT_TRUE(base::test::RunUntil([&] { return IsOnScreen(site); }));

  OmniboxViewViews* omnibox = BrowserView::GetBrowserViewForBrowser(browser())
                                  ->toolbar()
                                  ->location_bar_view()
                                  ->omnibox_view();
  ASSERT_TRUE(omnibox);
  ASSERT_FALSE(omnibox->HasFocus());
  views::test::ButtonTestApi(site).NotifyDefaultMouseClick();
  EXPECT_TRUE(base::test::RunUntil([&] { return omnibox->HasFocus(); }));
  EXPECT_FALSE(BubbleAt(site));
}

// On Chromium's own pages page info has no site panel (one line, no
// Extensions row): the site data button opens the extensions menu there.
IN_PROC_BROWSER_TEST_F(KoanSidebarTopRowBrowserTest,
                       SiteDataButtonOpensExtensionsMenuOnInternalPages) {
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL("chrome://version/")));
  KoanSidebarNavView* nav = WaitForView<KoanSidebarNavView>();
  ASSERT_TRUE(nav);
  views::Button* button = nav->site_data_button();
  ASSERT_TRUE(button);
  ASSERT_TRUE(base::test::RunUntil([&] { return IsOnScreen(button); }));

  views::test::ButtonTestApi(button).NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil([&] {
    views::Widget* bubble = BubbleAt(button);
    return bubble && !IsSitePanel(bubble);
  }));
  views::test::ButtonTestApi(button).NotifyDefaultMouseClick();
  EXPECT_TRUE(base::test::RunUntil([&] { return !BubbleAt(button); }));
}

#if BUILDFLAG(IS_LINUX)
// Linux has no menu bar: Zen's app menu button in the top row opens
// Chromium's app menu, whose Exit shows Koan's Quit key, Ctrl+Q, and whose
// other items show the keys in effect in Koan (#488).
IN_PROC_BROWSER_TEST_F(KoanSidebarTopRowBrowserTest, AppMenuButtonOffersExit) {
  KoanAppMenuButton* button = WaitForView<KoanAppMenuButton>();
  ASSERT_TRUE(button);
  ui::Accelerator key;
  ASSERT_TRUE(button->GetAcceleratorForCommandId(IDC_EXIT, &key));
  EXPECT_EQ(key, ui::Accelerator(ui::VKEY_Q, ui::EF_CONTROL_DOWN));
  // The menu shows the keys Koan runs them on, not Chromium's, which Zen
  // gave to other shortcuts (Ctrl+Shift+N: New Blank Window; Ctrl+S: compact
  // mode; Ctrl+Shift+D: pin the tab).
  ASSERT_TRUE(
      button->GetAcceleratorForCommandId(IDC_NEW_INCOGNITO_WINDOW, &key));
  EXPECT_EQ(key, ui::Accelerator(ui::VKEY_P,
                                 ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN));
  ASSERT_TRUE(button->GetAcceleratorForCommandId(IDC_SAVE_PAGE, &key));
  EXPECT_EQ(key,
            ui::Accelerator(ui::VKEY_S, ui::EF_CONTROL_DOWN | ui::EF_ALT_DOWN |
                                            ui::EF_SHIFT_DOWN));
  EXPECT_FALSE(button->GetAcceleratorForCommandId(IDC_BOOKMARK_ALL_TABS, &key));
  // A key Koan leaves alone stays Chromium's.
  ASSERT_TRUE(button->GetAcceleratorForCommandId(IDC_FIND, &key));
  EXPECT_EQ(key, ui::Accelerator(ui::VKEY_F, ui::EF_CONTROL_DOWN));

  // With the sidebar on the left (the default) the menu lines up with the
  // button's left edge and opens to the right, over the page, not to the
  // left of the window as from the toolbar's ⋮.
  ASSERT_FALSE(IsSidebarOnRight(button));
  EXPECT_TRUE(AlignsAppMenuWithLeadingEdge(button));
  button->ShowMenuWithFlags(views::MenuRunner::NO_FLAGS);
  ASSERT_TRUE(base::test::RunUntil([&] { return button->IsMenuShowing(); }));
  // (The block-style menu behind kAppMenuGlowUp has no AppMenuModel.)
  if (AppMenuModel* model = button->app_menu_model()) {
    EXPECT_TRUE(model->GetIndexOfCommandId(IDC_EXIT).has_value());
    views::SubmenuView* submenu =
        button->app_menu()->root_menu_item()->GetSubmenu();
    ASSERT_TRUE(base::test::RunUntil([&] {
      return submenu->GetWidget() && submenu->GetWidget()->IsVisible();
    }));
    // The menu as drawn: its container less the shadow around it.
    views::MenuScrollViewContainer* container =
        submenu->GetScrollViewContainer();
    gfx::Rect menu_bounds = container->GetBoundsInScreen();
    menu_bounds.Inset(container->outside_border_insets());
    const gfx::Rect button_bounds = button->GetBoundsInScreen();
    EXPECT_GE(menu_bounds.x(), button_bounds.x())
        << "menu " << menu_bounds.ToString() << ", button "
        << button_bounds.ToString();
    EXPECT_GT(menu_bounds.right(), button_bounds.right())
        << "menu " << menu_bounds.ToString() << ", button "
        << button_bounds.ToString();
  }
  button->CloseMenu();
  EXPECT_TRUE(base::test::RunUntil([&] { return !button->IsMenuShowing(); }));
}
#endif  // BUILDFLAG(IS_LINUX)

}  // namespace koan
