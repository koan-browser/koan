// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// A new tab never starts with another Space's page colour (#765). Upstream's
// Browser::OnActiveTabChanged() (Aura) copies the background colour of the
// tab shown before into the tab shown, for a new tab to show until it paints;
// copied into a tab with a page of its own (shown by a Space switch), the
// colour stayed (the renderer reports it only when it changes) and went on
// to the next new tab. koan::CopiesTabBackgroundColor() decides.

#include <optional>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/test/run_until.h"
#include "build/build_config.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/tab_groups/tab_group_id.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace koan {

namespace {

// The walk's colours (PR #747's test page): Work orange, Default blue.
constexpr SkColor kOrange = SkColorSetRGB(0xf7, 0xc5, 0x8a);
constexpr SkColor kBlue = SkColorSetRGB(0x9c, 0xc3, 0xf7);

GURL PageUrl(const char* color) {
  return GURL(std::string("data:text/html,<body style='background:%23") +
              color + "'><h1>Page</h1>");
}

std::optional<SkColor> ColorOf(content::WebContents* contents) {
  content::RenderWidgetHostView* view =
      contents->GetPrimaryMainFrame()->GetView();
  return view ? view->GetBackgroundColor() : std::nullopt;
}

class KoanNewTabBackgroundBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
  }

 protected:
  TabStripModel* tab_strip() { return browser()->GetTabStripModel(); }

  // Opens `url` in a new foreground tab of the active Space, as the URL bar
  // does; waits for it to load if `wait`.
  content::WebContents* Open(const GURL& url, bool wait = true) {
    NavigateParams params(browser(), url, ui::PAGE_TRANSITION_TYPED);
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
    if (wait) {
      ui_test_utils::NavigateToURL(&params);
    } else {
      Navigate(&params);
    }
    return params.navigated_or_inserted_contents;
  }

  // Waits until `contents` has painted its page, whose colour is `color`.
  [[nodiscard]] bool WaitForColor(content::WebContents* contents,
                                  SkColor color) {
    return base::test::RunUntil(
        [&] { return ColorOf(contents) == std::optional<SkColor>(color); });
  }
};

}  // namespace

// The issue's steps: an orange page in the first Space, a blue one in a
// second; back to the first Space, then a new tab there.
IN_PROC_BROWSER_TEST_F(KoanNewTabBackgroundBrowserTest,
                       NewTabAfterSpaceSwitchKeepsItsSpacesColour) {
  KoanWorkspaceController* spaces = GetSpaces(browser());
  ASSERT_TRUE(spaces);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  const tab_groups::TabGroupId first = *spaces->GetActiveSpace();
  content::WebContents* orange = Open(PageUrl("f7c58a"));
  ASSERT_TRUE(orange);
  ASSERT_TRUE(WaitForColor(orange, kOrange));

  spaces->CreateSpace(u"Work", u"", {});
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  const tab_groups::TabGroupId work = *spaces->GetActiveSpace();
  ASSERT_NE(first, work);
  content::WebContents* blue = Open(PageUrl("9cc3f7"));
  ASSERT_TRUE(blue);
  ASSERT_TRUE(WaitForColor(blue, kBlue));

  // Back to the first Space, on its orange page: the page keeps its own
  // colour (upstream gave it the blue page's, for good).
  spaces->SwitchTo(first);
  tab_strip()->ActivateTabAt(tab_strip()->GetIndexOfWebContents(orange));
  ASSERT_EQ(orange, tab_strip()->GetActiveWebContents());
  EXPECT_EQ(kOrange, ColorOf(orange));

  // A new tab of the first Space, still loading, starts with the orange
  // page's colour, never the blue one.
  content::WebContents* fresh =
      Open(embedded_test_server()->GetURL("/hung"), /*wait=*/false);
  ASSERT_TRUE(fresh);
  ASSERT_TRUE(fresh->GetController().IsInitialNavigation());
  EXPECT_NE(std::optional<SkColor>(kBlue), ColorOf(fresh));
#if !BUILDFLAG(IS_MAC)
  // (The Mac copies nothing: new tabs start with the theme's colour.)
  if (ColorOf(fresh)) {
    EXPECT_EQ(kOrange, ColorOf(fresh));
  }
#endif

  // The rule itself: a new tab takes the colour of a tab of its own Space
  // only; a tab with a page of its own takes none.
  EXPECT_TRUE(CopiesTabBackgroundColor(orange, fresh));
  EXPECT_FALSE(CopiesTabBackgroundColor(blue, fresh));
  EXPECT_FALSE(CopiesTabBackgroundColor(blue, orange));
  EXPECT_FALSE(CopiesTabBackgroundColor(fresh, orange));
}

}  // namespace koan
