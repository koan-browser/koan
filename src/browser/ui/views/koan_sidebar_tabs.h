// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_SIDEBAR_TABS_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_SIDEBAR_TABS_H_

#include <optional>

#include "base/memory/raw_ptr.h"
#include "ui/gfx/geometry/rect.h"

class TabStripView;

namespace content {
class BrowserContext;
}  // namespace content

namespace gfx {
class Canvas;
class Point;
}  // namespace gfx

namespace views {
class SizeBounds;
class View;
struct ProposedLayout;
}  // namespace views

namespace koan {

// Zen's rows between a Space's pinned and normal tabs: the separator with a
// "Clear" button (closes all unpinned tabs) and the "+ New Tab" row. They
// are installed by KoanSidebarTabsController in the active Space's tab group
// view, inside the scrolling tab list (Zen's pinned section, the separator
// and the normal tabs scroll together), and laid out by SpaceTabRows.
// Without a Space (e.g. Incognito) they sit in the tab strip, above the tab
// list, laid out by the TabStripView hooks below. Without the rows these lay
// out nothing.

// Hooks for TabStripView's vertical layout (tab_strip_view_layout.cc).
// The rows' height in the tab strip (both rows), 0 when they are not there.
int GetSidebarTabRowsHeight(const TabStripView* tab_strip_view);

// Appends the rows to `layout` at (0, `y`), `width` wide, and returns their
// height, if they are in the tab strip.
int PlaceSidebarTabRows(const TabStripView* tab_strip_view,
                        views::ProposedLayout& layout,
                        int width,
                        int y);

// With Zen's zen.view.show-newtab-button-top off (koan_prefs.h
// kShowNewTabButtonTop) the "+ New Tab" row is in the "end" rows instead,
// laid out after the Space's last tab, or after the tab list without a Space.
// The end rows have no height while the row is on top.

// Hook for the same layout, after the unpinned tabs: appends the end rows to
// `layout` at (0, `y`), `width` wide, and returns their height, if they are in
// the tab strip.
int PlaceSidebarEndRows(const TabStripView* tab_strip_view,
                        views::ProposedLayout& layout,
                        int width,
                        int y);

// For TabGroupViewVerticalLayout's one Koan hook (SpaceGroupRows,
// koan_folders.h): the rows' place among the children of `tab_group_view` in
// one layout pass. The rows are looked up once per pass, not once per child,
// which made a pass quadratic in the Space's tabs (#674).
class SpaceTabRows {
 public:
  // Tabs are inset by the strip's padding when `collapsed`, and so are the
  // rows; `tab_padding` is the gap after each tab.
  SpaceTabRows(const views::View* tab_group_view,
               bool collapsed,
               int tab_padding);
  SpaceTabRows(const SpaceTabRows&) = delete;
  SpaceTabRows& operator=(const SpaceTabRows&) = delete;
  ~SpaceTabRows();

  // Called before laying out each child `next_child` of the group and once
  // more with null after the last: if the rows are in this group and
  // `next_child` doesn't belong to the Space's pinned section (its pinned
  // tabs and folders), appends them to `layout` and returns the height the
  // caller moves down by (0 otherwise, and once they are placed). After the
  // pinned section they go at `y`, followed by the tab padding; without one at
  // the top of the group, in its top margin, as in the tab strip before. The
  // call after the last child also appends the end rows, at `y` (followed by
  // the tab padding unless they are empty).
  int Place(const views::View* next_child,
            int y,
            const views::SizeBounds& size_bounds,
            views::ProposedLayout& layout);

 private:
  const bool collapsed_;
  const int tab_padding_;
  // The rows still to place: only the active Space's group has them.
  raw_ptr<views::View> rows_ = nullptr;
  raw_ptr<views::View> end_rows_ = nullptr;
};

// The rows between the active Space's pinned and normal tabs, while they are
// drawn in its tab list: their bounds (the separator, then the New Tab row)
// in `target`'s coordinates, and how far down the separator ends (0 while it
// is hidden), the end of Zen's pinned section (koan_space_drag_logic.h).
struct SpaceSeparatorRows {
  gfx::Rect rows;
  int separator_height = 0;
};
std::optional<SpaceSeparatorRows> GetSpaceSeparatorRows(
    const TabStripView* tab_strip_view,
    const views::View* target);

// Whether `view` is Koan's rows view. Clicks on the rows must reach them, so
// they are never part of the window caption.
bool IsSidebarTabRowsView(const views::View* view);

// Hook for VerticalTabStyleViews::PaintTab: paints the background of `tab`,
// a vertical tab, as Zen's tab row (or Essentials tile when `pinned`) and
// returns true, or returns false (Koan's sidebar is off) to leave it to
// upstream. `selected` is true for the active and multi-selected tabs, `hover`
// is the hover animation's progress (0..1).
bool PaintSidebarTab(gfx::Canvas* canvas,
                     const views::View& tab,
                     bool pinned,
                     bool selected,
                     double hover,
                     float corner_radius);

// Hook for TabViewVerticalLayout: the gap between a tab's favicon and its
// title (Zen's 10px), or `upstream_value` with Koan's sidebar off.
int SidebarTabIconGap(int upstream_value);

// Hooks for VerticalTabStripRegionView's resizing: the expanded sidebar's
// width limits (Zen's 163 to 500px) and the width below which a drag
// collapses it, or upstream's `upstream_value` with Koan's sidebar off.
int SidebarMinWidth(int upstream_value);
int SidebarMaxWidth(int upstream_value);
int SidebarCollapseSnapWidth(int upstream_value);

// Hook for TabView::UpdateHoverCard and TabGroupView::UpdateHoverCard:
// whether a hover card may show for a tab or a group header. Zen shows none
// (browser.tabs.hoverPreview.enabled=false); upstream's with Koan's sidebar
// off. Updates that hide a card still reach the controller.
bool ShowsTabHoverCards();

// Whether a loading tab of `context` shows Chromium's throbber. Zen keeps the
// favicon there instead (zen.theme.hide-tab-throbber, vertical-tabs.css,
// prefs::kHideTabThrobber); upstream's with Koan's sidebar off.
// AdjustTabData() applies it.
bool ShowsTabThrobber(content::BrowserContext* context);

// VerticalTabStripRegionView::IsPositionInWindowCaption(): whether `point` (in
// `region`'s coordinates) is client area that upstream would make window
// caption: the Create-a-Space form (IsInSpaceForm()), Koan's views in the top
// row (IsOnSidebarHeaderView()) and, on macOS and Linux, the empty space
// below the tabs (on macOS the tab list's own empty part; on Linux also the
// space below the tab list, upstream's bottom container but its buttons,
// which is most of what is visible), so that their clicks reach the views
// (on macOS a caption
// point never does, AppKit takes it; on Linux the frame's
// WindowEventFilterLinux takes a caption click before the views, and a
// double-click there maximises the window). Koan moves the window from the
// empty space itself (KoanSidebarTabsController): on macOS on a press, on
// Linux on a drag.
bool IsSidebarClientArea(const views::View* tab_strip_view,
                         views::View* region,
                         const gfx::Point& point);

// Whether `point` (in `region`'s coordinates) is the sidebar's empty space:
// the view under it is inside `tab_strip_view`'s scroll view of unpinned
// tabs, and not on a tab, a split view, a group or folder header, a Space
// header, a button or the New Tab and Clear rows (Zen's
// .zen-workspace-empty-space); on Linux also the space below the tab list
// (see IsSidebarClientArea()). By the view under the point, not by the view
// a press is dispatched to: a press a view turns down goes on to its parents
// (RootView::OnMousePressed()), e.g. a ⌘-click that deselects a tab, and the
// tab's parents are empty space.
bool IsSidebarEmptySpace(const views::View* tab_strip_view,
                         views::View* region,
                         const gfx::Point& point);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_SIDEBAR_TABS_H_
