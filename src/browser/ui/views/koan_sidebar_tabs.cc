// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_sidebar_tabs.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/task/sequenced_task_runner.h"
#include "build/build_config.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/tab_strip_region_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/tabs/common/split_tab_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_collection_animating_layout_manager.h"
#include "chrome/browser/ui/views/tabs/common/tab_collection_node.h"
#include "chrome/browser/ui/views/tabs/common/tab_group_header_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_group_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_strip_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_view.h"
#include "chrome/browser/ui/views/tabs/common/unpinned_tab_container_view.h"
#include "chrome/browser/ui/views/tabs/dragging/tab_drag_controller.h"
#include "chrome/browser/ui/views/tabs/vertical/vertical_tab_strip_bottom_container.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_group.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/web_contents.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_host_prefs.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/ui/color/koan_color_id.h"
#include "koan/browser/ui/vector_icons/vector_icons.h"
#include "koan/browser/ui/views/koan_agent_indicator.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_compact_mode.h"
#include "koan/browser/ui/views/koan_compact_mode_controller.h"
#include "koan/browser/ui/views/koan_essentials.h"
#include "koan/browser/ui/views/koan_folders.h"
#include "koan/browser/ui/views/koan_haptics.h"
#include "koan/browser/ui/views/koan_pinned.h"
#include "koan/browser/ui/views/koan_pinned_tabs.h"
#include "koan/browser/ui/views/koan_shortcuts.h"
#include "koan/browser/ui/views/koan_sidebar_header.h"
#include "koan/browser/ui/views/koan_sidebar_metrics.h"
#include "koan/browser/ui/views/koan_sidebar_tabs_controller.h"
#include "koan/browser/ui/views/koan_space_header.h"
#include "koan/browser/ui/views/koan_space_profile_menu.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_tab_drag.h"
#include "koan/browser/ui/views/koan_tab_strip_batch.h"
#include "koan/browser/ui/views/koan_toast.h"
#include "koan/browser/ui/views/koan_url_bar_controller.h"
#include "koan/browser/ui/views/koan_window_drag.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/browser/ui/views/koan_zen_window_drag.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/resize_area.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/scrollbar/scroll_bar.h"
#include "ui/views/controls/separator.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/layout_types.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace koan {

namespace {

gfx::FontList FontOfSize(int size, gfx::Font::Weight weight) {
  const gfx::FontList base;
  return base.DeriveWithSizeDelta(size - base.GetFontSize())
      .DeriveWithWeight(weight);
}

// The platform's text for the shortcut `key` with the platform's
// accelerator modifier (Cmd on macOS, Ctrl elsewhere) and `modifiers`.
std::u16string ShortcutText(ui::KeyboardCode key, int modifiers = 0) {
  return ui::Accelerator(key, ui::EF_PLATFORM_ACCELERATOR | modifiers)
      .GetShortcutText();
}

// Text drawn at a fixed position starts at the leading edge.
int LeadingTextAlignment() {
  return base::i18n::IsRTL() ? gfx::Canvas::TEXT_ALIGN_RIGHT
                             : gfx::Canvas::TEXT_ALIGN_LEFT;
}

// `rect`, in `view`'s left-to-right coordinates, where it paints in the UI's
// direction.
gfx::Rect Mirrored(const views::View* view, const gfx::Rect& rect) {
  return gfx::Rect(view->GetMirroredXWithWidthInView(rect.x(), rect.width()),
                   rect.y(), rect.width(), rect.height());
}

void PaintSeparatorLine(gfx::Canvas* canvas,
                        const views::View* view,
                        int x,
                        int width) {
  cc::PaintFlags flags;
  flags.setColor(
      view->GetColorProvider()->GetColor(kColorKoanSidebarSeparator));
  canvas->DrawRect(
      Mirrored(view, gfx::Rect(x, view->height() / 2, std::max(0, width), 1)),
      flags);
}

// Whether `view`, a child of a Space's tab group view, is in the Space's
// pinned section: a pinned tab's row, a split view of pinned tabs (a split
// view's tabs are pinned together), or a folder's row (folder tabs are
// pinned, koan_folders.h).
bool IsInPinnedSection(const views::View* view) {
  if (IsFolderRowView(view)) {
    return true;
  }
  if (const auto* tab_view = views::AsViewClass<TabView>(view)) {
    return IsPinnedForUser(tab_view->GetTabInterface());
  }
  if (!views::IsViewClass<SplitTabView>(view)) {
    return false;
  }
  return std::ranges::any_of(view->children(), [](const views::View* child) {
    const auto* tab_view = views::AsViewClass<TabView>(child);
    return tab_view && IsPinnedForUser(tab_view->GetTabInterface());
  });
}

// The tab group view of the Space `focused` (the window's active one) in
// `strip`, where the rows go, or null without one.
TabGroupView* SpaceTabsView(const TabStripView* strip,
                            std::optional<tab_groups::TabGroupId> focused) {
  const UnpinnedTabContainerView* container =
      focused ? strip->GetUnpinnedTabsContainer() : nullptr;
  if (!container) {
    return nullptr;
  }
  for (views::View* child : container->children()) {
    auto* group = views::AsViewClass<TabGroupView>(child);
    // A closing group animating out has lost its node.
    if (group && group->collection_node() &&
        group->GetTabGroup().id() == *focused) {
      return ShowsSpaceHeader(group) ? group : nullptr;
    }
  }
  return nullptr;
}

// After the rows left `group`: its animating layout manager keys its layout
// maps by child view (raw_ptr), and only rebuilds its starting map when an
// animation starts or ends, so it would keep the rows there, to dangle once
// they are deleted (when the window closes, say, while the group view, a
// closing Space animating out, outlives them). Recomputes its target and
// rebuilds both maps from its current children. Needs an open widget, which
// MoveRowsTo() checks: a closed one skips the recomputation.
void ForgetRows(TabGroupView* group) {
  // Now, even in a bulk change: the target must lose the rows before the
  // maps are rebuilt from it.
  const ScopedTabStripLayoutNow layout_now;
  static_cast<TabCollectionAnimatingLayoutManager*>(group->GetLayoutManager())
      ->ResetViewsToTargetLayout({});
}

// Zen's focus order in a Space: the pinned tabs, Clear, New Tab, then the
// other tabs, then the end rows' New Tab. `rows` and `end_rows` are children
// of `group`.
void PlaceRowsInFocusList(views::View* rows,
                          views::View* end_rows,
                          TabGroupView* group) {
  if (!group->collection_node()) {
    return;
  }
  const TabCollectionNode::ChildViews children =
      group->collection_node()->GetDirectChildren();
  views::View* last_pinned = nullptr;
  views::View* first_normal = nullptr;
  for (views::View* child : children) {
    if (!IsInPinnedSection(child)) {
      first_normal = child;
      break;
    }
    last_pinned = child;
  }
  // (A dragged tab's view may be elsewhere for the drag.)
  if (last_pinned && last_pinned->parent() == group) {
    rows->InsertAfterInFocusList(last_pinned);
  } else if (!last_pinned && first_normal && first_normal->parent() == group) {
    rows->InsertBeforeInFocusList(first_normal);
  }
  if (!first_normal) {
    end_rows->InsertAfterInFocusList(rows);
  } else if (views::View* last = children[children.size() - 1];
             last->parent() == group) {
    end_rows->InsertAfterInFocusList(last);
  }
}

}  // namespace

// Zen's "+ New Tab" row.
class KoanNewTabRow : public views::Button {
  METADATA_HEADER(KoanNewTabRow, views::Button)

 public:
  explicit KoanNewTabRow(base::RepeatingClosure open_new_tab)
      : views::Button(std::move(open_new_tab)) {
    SetTooltipText(u"New Tab (" + ShortcutText(ui::VKEY_T) + u")");
    GetViewAccessibility().SetName(u"New Tab");
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(),
                                                  SidebarRowCornerRadius());
  }

  // Whether the row is drawn as the selected one, like Zen's while its URL
  // bar is open instead of a new tab.
  void SetSelected(bool selected) {
    if (selected_ != selected) {
      selected_ = selected;
      SchedulePaint();
    }
  }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0, SidebarRowHeight());
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const ui::ColorProvider* provider = GetColorProvider();
    if (selected_) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(provider->GetColor(kColorKoanSidebarTabSelected));
      canvas->DrawRoundRect(GetLocalBounds(), SidebarRowCornerRadius(), flags);
    } else if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(provider->GetColor(GetState() == STATE_PRESSED
                                            ? kColorKoanSidebarRowPressed
                                            : kColorKoanSidebarRowHovered));
      canvas->DrawRoundRect(GetLocalBounds(), SidebarRowCornerRadius(), flags);
    }

    // Zen's [in-urlbar] row has the selected tab's text colour, not the 70%
    // of the plain row (vertical-tabs.css).
    const ui::ColorId color_id =
        selected_ ? ui::ColorId(kColorToolbarText)
                  : ui::ColorId(kColorKoanSidebarNewTabForeground);
    const SkColor color = provider->GetColor(color_id);
    const bool expanded = width() >= kMinExpandedRowWidth;
    const gfx::Rect icon(
        expanded ? kNewTabIconX : (width() - kNewTabIconSize) / 2,
        (height() - kNewTabIconSize) / 2, kNewTabIconSize, kNewTabIconSize);
    const gfx::Rect mirrored_icon = Mirrored(this, icon);
    canvas->DrawImageInt(
        gfx::CreateVectorIcon(vector_icons::kAdd2Icon, kNewTabIconSize, color),
        mirrored_icon.x(), mirrored_icon.y());
    if (expanded) {
      canvas->DrawStringRectWithFlags(
          u"New Tab", gfx::FontList(), color,
          Mirrored(this, gfx::Rect(kNewTabLabelX, 0, width() - kNewTabLabelX,
                                   height())),
          LeadingTextAlignment());
    }
  }

 private:
  bool selected_ = false;
};

BEGIN_METADATA(KoanNewTabRow)
END_METADATA

// Zen's "Clear" button, at the trailing end of the separator. Until the
// pointer is over the sidebar (or the button has focus) the separator's line
// runs through it.
class KoanClearButton : public views::Button {
  METADATA_HEADER(KoanClearButton, views::Button)

 public:
  KoanClearButton(base::RepeatingClosure clear,
                  base::RepeatingCallback<std::u16string()> tooltip)
      : views::Button(std::move(clear)),
        tooltip_(std::move(tooltip)),
        font_(FontOfSize(kClearFontSize, gfx::Font::Weight::MEDIUM)) {
    GetViewAccessibility().SetName(u"Clear");
    GetViewAccessibility().SetDescription(u"Close all unpinned tabs");
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(),
                                                  SidebarRowCornerRadius());
  }

  void SetSidebarHovered(bool hovered) {
    if (sidebar_hovered_ != hovered) {
      sidebar_hovered_ = hovered;
      SchedulePaint();
    }
  }

  // Zen shows the arrow only when Clear closes every unpinned tab.
  void SetShowIcon(bool show) {
    if (show_icon_ != show) {
      show_icon_ = show;
      PreferredSizeChanged();
    }
  }

  // Whether the button shows "Clear" rather than the line.
  bool GetRevealed() const {
    return sidebar_hovered_ || HasFocus() || GetState() == STATE_HOVERED ||
           GetState() == STATE_PRESSED;
  }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    int width = kClearPadding + gfx::GetStringWidth(u"Clear", font_);
    if (show_icon_) {
      width += kClearIconSize + kClearIconGap;
    }
    return gfx::Size(width, kSeparatorRowHeight);
  }

  // The shortcut in it follows the user's binding.
  std::u16string GetRenderedTooltipText(
      const gfx::Point& point) const override {
    return tooltip_.Run();
  }

  void OnFocus() override {
    views::Button::OnFocus();
    SchedulePaint();
  }

  void OnBlur() override {
    views::Button::OnBlur();
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    if (!GetRevealed()) {
      PaintSeparatorLine(canvas, this, 0, width() - kSeparatorInset);
      return;
    }
    const bool hovered =
        GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    const SkColor color = GetColorProvider()->GetColor(
        hovered ? kColorKoanSidebarClearForegroundHovered
                : kColorKoanSidebarClearForeground);
    int x = kClearPadding;
    if (show_icon_) {
      // Pressing nudges the arrow down, like Zen's.
      const gfx::Rect icon = Mirrored(
          this,
          gfx::Rect(x,
                    (height() - kClearIconSize) / 2 +
                        (GetState() == STATE_PRESSED ? kClearPressedOffset : 0),
                    kClearIconSize, kClearIconSize));
      canvas->DrawImageInt(
          gfx::CreateVectorIcon(kKoanDartDownIcon, kClearIconSize, color),
          icon.x(), icon.y());
      x += kClearIconSize + kClearIconGap;
    }
    canvas->DrawStringRectWithFlags(
        u"Clear", font_, color,
        Mirrored(this, gfx::Rect(x, 0, width() - x, height())),
        LeadingTextAlignment());
  }

 private:
  const base::RepeatingCallback<std::u16string()> tooltip_;
  const gfx::FontList font_;
  bool sidebar_hovered_ = false;
  bool show_icon_ = true;
};

BEGIN_METADATA(KoanClearButton)
ADD_READONLY_PROPERTY_METADATA(bool, Revealed)
END_METADATA

// Zen's separator between the pinned and the unpinned tabs: a line with the
// Clear button (closes the unpinned tabs) at its end.
class KoanClearTabsRow : public views::View {
  METADATA_HEADER(KoanClearTabsRow, views::View)

 public:
  KoanClearTabsRow(base::RepeatingClosure clear,
                   base::RepeatingCallback<std::u16string()> tooltip) {
    button_ = AddChildView(std::make_unique<KoanClearButton>(
        std::move(clear), std::move(tooltip)));
  }

  KoanClearButton* button() { return button_; }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0, kSeparatorRowHeight);
  }

  void Layout(PassKey) override {
    const int button_width = button_->GetPreferredSize().width();
    button_->SetBounds(width() - kSeparatorRowPadding - button_width, 0,
                       button_width, height());
  }

  void ChildPreferredSizeChanged(views::View* child) override {
    InvalidateLayout();
  }

  void ChildVisibilityChanged(views::View* child) override { SchedulePaint(); }

  void OnPaint(gfx::Canvas* canvas) override {
    // Without the button the line runs to the end, short by the inset.
    const int start = kSeparatorRowPadding + kSeparatorInset;
    const int end = button_->GetVisible() ? button_->x() : width() - start;
    PaintSeparatorLine(canvas, this, start, end - start);
  }

 private:
  raw_ptr<KoanClearButton> button_ = nullptr;
};

BEGIN_METADATA(KoanClearTabsRow)
END_METADATA

// The rows Koan puts between the pinned and the unpinned tabs of the vertical
// tab strip, laid out by PlaceSidebarTabRows, or (the "end" rows) after the
// unpinned tabs, laid out by PlaceSidebarEndRows.
class KoanSidebarTabRowsView : public views::View {
  METADATA_HEADER(KoanSidebarTabRowsView, views::View)

 public:
  KoanSidebarTabRowsView(base::RepeatingClosure open_new_tab,
                         base::RepeatingClosure clear,
                         base::RepeatingCallback<std::u16string()> tooltip) {
    clear_row_ = AddChildView(std::make_unique<KoanClearTabsRow>(
        std::move(clear), std::move(tooltip)));
    new_tab_row_ =
        AddChildView(std::make_unique<KoanNewTabRow>(std::move(open_new_tab)));
  }

  // The end rows: only a New Tab row, Zen's with
  // zen.view.show-newtab-button-top off.
  explicit KoanSidebarTabRowsView(base::RepeatingClosure open_new_tab) {
    new_tab_row_ =
        AddChildView(std::make_unique<KoanNewTabRow>(std::move(open_new_tab)));
  }

  // Null in the end rows.
  KoanClearTabsRow* clear_row() { return clear_row_; }
  KoanNewTabRow* new_tab_row() { return new_tab_row_; }
  bool at_end() const { return !clear_row_; }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    int height = 0;
    for (const views::View* row : children()) {
      if (row->GetVisible()) {
        height += row->GetPreferredSize().height();
      }
    }
    return gfx::Size(0, height);
  }

  void Layout(PassKey) override {
    // Inset like the tabs. In a Space's tab list the group's layout gives
    // them the tabs' bounds already.
    const int inset =
        views::IsViewClass<TabStripView>(parent()) ? SidebarStripInset() : 0;
    int y = 0;
    for (views::View* row : children()) {
      if (!row->GetVisible()) {
        continue;
      }
      const int height = row->GetPreferredSize().height();
      row->SetBounds(inset, y, std::max(0, width() - 2 * inset), height);
      y += height;
    }
  }

  void ChildVisibilityChanged(views::View* child) override {
    PreferredSizeChanged();
  }

 private:
  raw_ptr<KoanClearTabsRow> clear_row_ = nullptr;
  raw_ptr<KoanNewTabRow> new_tab_row_ = nullptr;
};

BEGIN_METADATA(KoanSidebarTabRowsView)
END_METADATA

namespace {

// `host`'s rows between the pinned and unpinned tabs, or its end rows.
views::View* FindRows(const views::View* host, bool at_end) {
  for (views::View* child : host->children()) {
    if (auto* rows = views::AsViewClass<KoanSidebarTabRowsView>(child);
        rows && rows->at_end() == at_end) {
      return rows;
    }
  }
  return nullptr;
}

// Appends `rows` (if any) to `layout` at (`x`, `y`) and returns their height.
int PlaceRows(views::View* rows,
              views::ProposedLayout& layout,
              int x,
              int y,
              int width) {
  if (!rows) {
    return 0;
  }
  const int height = rows->GetPreferredSize().height();
  layout.child_layouts.emplace_back(rows, rows->GetVisible(),
                                    gfx::Rect(x, y, width, height));
  return height;
}

// Zen's container indicator (Firefox's .tab-context-line, #318): a line in
// the container's colour at the start edge of a tab in a container other
// than its Space's (zen.workspaces.hide-default-container-indicator: the
// Space's own tabs show none), 2px across a row inset by half the corner
// radius, 3px down an Essentials tile clipped to its corners. An Essential
// compares with the Space shown. A Space's tabs are in its profile (#744), so
// a row shows it only in the cases containers::ShowsContainerLine() lists.
void PaintContainerLine(gfx::Canvas* canvas,
                        const views::View& view,
                        const BrowserView* browser_view,
                        bool pinned,
                        float corner_radius) {
  constexpr int kRowLineWidth = 2;
  constexpr int kTileLineWidth = 3;
  const TabView* tab_view = views::AsViewClass<TabView>(&view);
  const tabs::TabInterface* tab =
      tab_view ? tab_view->GetTabInterface() : nullptr;
  const std::optional<containers::ContainerId> container =
      tab ? containers::ContainerOf(tab->GetContents()) : std::nullopt;
  // (Most tabs are in none: no Space to look up.)
  if (!container || container->kind != containers::ContainerKind::kUser) {
    return;
  }
  const KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  KoanWorkspaceController* spaces =
      controller && controller->workspaces() &&
              controller->workspaces()->IsEnabled()
          ? controller->workspaces()
          : nullptr;
  const std::optional<tab_groups::TabGroupId> space =
      !spaces ? std::nullopt
              : (pinned ? spaces->GetActiveSpace() : tab->GetGroup());
  const std::optional<containers::ContainerId> space_container =
      space ? containers::SpaceContainerFromString(
                  spaces->GetSpaceContainer(*space))
            : std::nullopt;
  if (!containers::ShowsContainerLine(container, space_container)) {
    return;
  }
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(view.GetColorProvider()->GetColor(ContainerLineColorId(
      Profile::FromBrowserContext(tab->GetContents()->GetBrowserContext()),
      *container,
      view.GetWidget() && view.GetWidget()->ShouldPaintAsActive())));
  const gfx::Rect bounds = view.GetLocalBounds();
  if (pinned) {
    gfx::ScopedCanvas scoped(canvas);
    canvas->ClipPath(SkPath::RRect(gfx::RectFToSkRect(gfx::RectF(bounds)),
                                   corner_radius, corner_radius),
                     /*do_anti_alias=*/true);
    canvas->DrawRect(
        gfx::Rect(view.GetMirroredXWithWidthInView(0, kTileLineWidth), 0,
                  kTileLineWidth, bounds.height()),
        flags);
    return;
  }
  const int inset = static_cast<int>(corner_radius / 2);
  canvas->DrawRoundRect(
      gfx::RectF(view.GetMirroredXWithWidthInView(0, kRowLineWidth), inset,
                 kRowLineWidth, std::max(0, bounds.height() - 2 * inset)),
      kRowLineWidth / 2.f, flags);
}

// Agent control's mark (.agent/notes/agent-control.md section 6.2): the
// agent's dot in the top trailing corner of a tab an agent holds, as on the
// indicator's chip.
void PaintAgentDot(gfx::Canvas* canvas,
                   const views::View& view,
                   const BrowserView* browser_view) {
  constexpr int kDotSize = 6;
  constexpr int kDotInset = 4;
  const TabView* tab_view = views::AsViewClass<TabView>(&view);
  const tabs::TabInterface* tab =
      tab_view ? tab_view->GetTabInterface() : nullptr;
  const KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  if (!tab || !controller || !controller->agent_indicator() ||
      !controller->agent_indicator()->IsAgentTab(tab->GetContents())) {
    return;
  }
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(view.GetColorProvider()->GetColor(kColorKoanAgentAccent));
  const int x = view.GetMirroredXWithWidthInView(
      view.width() - kDotInset - kDotSize, kDotSize);
  canvas->DrawCircle(
      gfx::PointF(x + kDotSize / 2.f, kDotInset + kDotSize / 2.f),
      kDotSize / 2.f, flags);
}

}  // namespace

int GetSidebarTabRowsHeight(const TabStripView* tab_strip_view) {
  int height = 0;
  for (const bool at_end : {false, true}) {
    if (const views::View* rows = FindRows(tab_strip_view, at_end)) {
      height += rows->GetPreferredSize().height();
    }
  }
  return height;
}

int PlaceSidebarTabRows(const TabStripView* tab_strip_view,
                        views::ProposedLayout& layout,
                        int width,
                        int y) {
  return PlaceRows(FindRows(tab_strip_view, /*at_end=*/false), layout, 0, y,
                   width);
}

int PlaceSidebarEndRows(const TabStripView* tab_strip_view,
                        views::ProposedLayout& layout,
                        int width,
                        int y) {
  return PlaceRows(FindRows(tab_strip_view, /*at_end=*/true), layout, 0, y,
                   width);
}

SpaceTabRows::SpaceTabRows(const views::View* tab_group_view,
                           bool collapsed,
                           int tab_padding)
    : collapsed_(collapsed), tab_padding_(tab_padding) {
  // Only the active Space has them (the other Spaces' groups are hidden).
  if (!static_cast<const TabGroupView*>(tab_group_view)->IsGroupFocused()) {
    return;
  }
  for (views::View* child : tab_group_view->children()) {
    if (auto* rows = views::AsViewClass<KoanSidebarTabRowsView>(child)) {
      (rows->at_end() ? end_rows_ : rows_) = rows;
    }
  }
}

SpaceTabRows::~SpaceTabRows() = default;

int SpaceTabRows::Place(const views::View* next_child,
                        int y,
                        const views::SizeBounds& size_bounds,
                        views::ProposedLayout& layout) {
  if (!rows_ && !end_rows_) {
    return 0;
  }
  const int x = collapsed_ ? SidebarStripInset() : 0;
  const int width = size_bounds.width().is_bounded()
                        ? std::max(0, size_bounds.width().value() - x)
                        : 0;
  int moved = 0;
  if (rows_ && !(next_child && IsInPinnedSection(next_child))) {
    const bool after_pinned =
        std::ranges::any_of(layout.child_layouts, [](const auto& child_layout) {
          return IsInPinnedSection(child_layout.child_view);
        });
    const int height = rows_->GetPreferredSize().height();
    layout.child_layouts.emplace_back(
        rows_.get(), true, gfx::Rect(x, after_pinned ? y : 0, width, height));
    moved = after_pinned ? height + tab_padding_ : height;
    rows_ = nullptr;
  }
  // The end rows, after the last tab (an empty row when hidden).
  if (end_rows_ && !next_child) {
    const int height = PlaceRows(end_rows_.get(), layout, x, y + moved, width);
    if (height) {
      moved += height + tab_padding_;
    }
    end_rows_ = nullptr;
  }
  return moved;
}

std::optional<SpaceSeparatorRows> GetSpaceSeparatorRows(
    const TabStripView* tab_strip_view,
    const views::View* target) {
  const UnpinnedTabContainerView* container =
      tab_strip_view->GetUnpinnedTabsContainer();
  if (!container) {
    return std::nullopt;
  }
  for (const views::View* child : container->children()) {
    const auto* group = views::AsViewClass<TabGroupView>(child);
    auto* rows = group && group->IsGroupFocused()
                     ? views::AsViewClass<KoanSidebarTabRowsView>(
                           FindRows(group, /*at_end=*/false))
                     : nullptr;
    if (!rows || !rows->IsDrawn()) {
      continue;
    }
    const views::View* separator = rows->clear_row();
    return SpaceSeparatorRows{
        .rows = views::View::ConvertRectToTarget(rows, target,
                                                 rows->GetLocalBounds()),
        .separator_height =
            separator->GetVisible() ? separator->bounds().bottom() : 0};
  }
  return std::nullopt;
}

bool IsEmptyTabView(const views::View* view) {
  const TabView* tab_view = views::AsViewClass<TabView>(view);
  return tab_view && IsEmptyTab(tab_view->GetTabInterface());
}

bool IsSidebarTabRowsView(const views::View* view) {
  return views::IsViewClass<KoanSidebarTabRowsView>(view);
}

bool PaintSidebarTab(gfx::Canvas* canvas,
                     const views::View& tab,
                     bool pinned,
                     bool selected,
                     double hover,
                     float corner_radius) {
  const ui::ColorProvider* provider = tab.GetColorProvider();
  if (!features::IsSidebarEnabled() || !provider) {
    return false;
  }
  const BrowserView* browser_view =
      tab.GetWidget() ? BrowserView::GetBrowserViewForNativeWindow(
                            tab.GetWidget()->GetNativeWindow())
                      : nullptr;
  // Zen unselects the current tab while its URL bar is open for a new tab:
  // the "+ New Tab" row is the selected one then.
  if (selected && browser_view) {
    if (const KoanBrowserViewController* controller =
            KoanBrowserViewController::From(browser_view);
        controller && controller->url_bar()->is_new_tab()) {
      selected = false;
    }
  }
  if (pinned) {
    PaintEssentialsTile(canvas, tab, selected, hover, corner_radius);
    PaintContainerLine(canvas, tab, browser_view, pinned, corner_radius);
    PaintAgentDot(canvas, tab, browser_view);
    return true;
  }
  SkColor color = SK_ColorTRANSPARENT;
  if (selected) {
    color = provider->GetColor(kColorKoanSidebarTabSelected);
  } else if (hover > 0) {
    const SkColor hovered = provider->GetColor(kColorKoanSidebarTabHovered);
    color = SkColorSetA(hovered,
                        static_cast<SkAlpha>(SkColorGetA(hovered) * hover));
  }
  if (SkColorGetA(color)) {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(color);
    canvas->DrawRoundRect(gfx::RectF(tab.GetLocalBounds()), corner_radius,
                          flags);
  }
  PaintContainerLine(canvas, tab, browser_view, pinned, corner_radius);
  PaintAgentDot(canvas, tab, browser_view);
  return true;
}

bool ShowsTabHoverCards() {
  return !features::IsSidebarEnabled();
}

bool ShowsTabThrobber(content::BrowserContext* context) {
  // The host's setting for a tab of one of Koan's real profiles (#759).
  return !features::IsSidebarEnabled() || !context ||
         !KoanPrefsOf(context).GetBoolean(prefs::kHideTabThrobber);
}

#if BUILDFLAG(IS_LINUX)
// Whether `point` (in `region`'s coordinates) is the sidebar's empty space
// below the tab list: the part of upstream's bottom container (the flexible
// spacer between the tabs and Koan's bottom bar) that is none of its
// buttons, and the gap between the tab list and it. Upstream's tab list is
// only as tall as its tabs, so this is most of what a user sees as empty,
// and VerticalTabStripBottomContainer::IsPositionInWindowCaption() makes
// all of it caption. A press there goes to the container (or, in the gap,
// to the column) and on to the region's handlers.
bool IsSidebarSpaceBelowTabs(const views::View* tab_strip_view,
                             views::View* region,
                             const gfx::Point& point) {
  auto* sidebar = views::AsViewClass<VerticalTabStripRegionView>(region);
  views::View* bottom = sidebar ? sidebar->GetBottomContainer() : nullptr;
  views::View* column = bottom ? bottom->parent() : nullptr;
  if (!features::IsSidebarEnabled() || !tab_strip_view || !column ||
      tab_strip_view->parent() != column || !column->GetVisible() ||
      !bottom->GetVisible() || !region->GetLocalBounds().Contains(point)) {
    return false;
  }
  const gfx::Point in_column =
      views::View::ConvertPointToTarget(region, column, point);
  if (!column->GetLocalBounds().Contains(in_column) ||
      in_column.y() < tab_strip_view->bounds().bottom() ||
      in_column.y() >= bottom->bounds().bottom()) {
    return false;
  }
  // Not on the column's other views (Koan's bottom bar, media controls ...)
  // nor on the container's buttons.
  for (views::View* parent : {column, bottom}) {
    for (const views::View* child : parent->children()) {
      if (child != bottom && child->GetVisible() &&
          child->HitTestPoint(
              views::View::ConvertPointToTarget(column, child, in_column))) {
        return false;
      }
    }
  }
  // And nothing else over it (the edge's resize area, say).
  const views::View* target = region->GetEventHandlerForPoint(point);
  return target == bottom || target == column;
}
#endif

bool IsSidebarEmptySpace(const views::View* tab_strip_view,
                         views::View* region,
                         const gfx::Point& point) {
  const auto* strip = views::AsViewClass<TabStripView>(tab_strip_view);
  const views::ScrollView* scroll =
      strip ? strip->unpinned_tabs_scroll_view() : nullptr;
  if (!features::IsSidebarEnabled() || !scroll || !region ||
      !region->GetLocalBounds().Contains(point)) {
    return false;
  }
#if BUILDFLAG(IS_LINUX)
  if (IsSidebarSpaceBelowTabs(tab_strip_view, region, point)) {
    return true;
  }
#endif
  const views::View* target = region->GetEventHandlerForPoint(point);
  for (const views::View* view = target; view; view = view->parent()) {
    if (view == scroll) {
      return true;
    }
    if (views::IsViewClass<TabView>(view) ||
        views::IsViewClass<SplitTabView>(view) ||
        views::IsViewClass<TabGroupHeaderView>(view) ||
        views::IsViewClass<KoanSpaceHeaderView>(view) ||
        views::IsViewClass<views::Button>(view) ||
        views::IsViewClass<views::ScrollBar>(view) ||
        IsSidebarTabRowsView(view)) {
      return false;
    }
  }
  return false;
}

bool IsSidebarClientArea(const views::View* tab_strip_view,
                         views::View* region,
                         const gfx::Point& point) {
  if (IsInSpaceForm(tab_strip_view, region, point)) {
    return true;
  }
  // Koan's navigation buttons in the top row: upstream's row knows only its
  // own buttons and makes the rest of itself caption.
  if (IsOnSidebarHeaderView(region, point)) {
    return true;
  }
#if BUILDFLAG(IS_LINUX)
  // The empty space below the tab list (on the Mac too, most likely: to be
  // checked there).
  if (IsSidebarSpaceBelowTabs(tab_strip_view, region, point)) {
    return true;
  }
#endif
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
  // Upstream makes the scroll view's empty part below its contents caption
  // (TabStripView::IsPositionInWindowCaption()); the rest of it is client
  // area already.
  const auto* strip = views::AsViewClass<TabStripView>(tab_strip_view);
  const views::ScrollView* scroll =
      strip ? strip->unpinned_tabs_scroll_view() : nullptr;
  if (!features::IsSidebarEnabled() || !scroll || !scroll->GetVisible()) {
    return false;
  }
  const gfx::Point in_scroll =
      views::View::ConvertPointToTarget(region, scroll, point);
  if (!scroll->HitTestPoint(in_scroll)) {
    return false;
  }
  const views::ScrollBar* bar = scroll->vertical_scroll_bar();
  return !bar || !bar->GetVisible() ||
         !bar->HitTestPoint(
             views::View::ConvertPointToTarget(scroll, bar, in_scroll));
#else
  return false;
#endif
}

int SidebarTabIconGap(int upstream_value) {
  return features::IsSidebarEnabled() ? kSidebarTabIconGap : upstream_value;
}

int SidebarMinWidth(int upstream_value) {
  return features::IsSidebarEnabled() ? kSidebarMinWidth : upstream_value;
}

int SidebarMaxWidth(int upstream_value) {
  return features::IsSidebarEnabled() ? kSidebarMaxWidth : upstream_value;
}

int SidebarCollapseSnapWidth(int upstream_value) {
  // Halfway between the collapsed and the narrowest expanded width, as
  // upstream does with its own minimum.
  return features::IsSidebarEnabled()
             ? (kSidebarMinWidth + tabs::kVerticalTabStripCollapsedWidth) / 2
             : upstream_value;
}

KoanSidebarTabsController::KoanSidebarTabsController(BrowserView* browser_view)
    : browser_view_(browser_view) {}

KoanSidebarTabsController::~KoanSidebarTabsController() = default;

void KoanSidebarTabsController::OnAddedToWidget() {
  if (started_ || !features::IsSidebarEnabled()) {
    return;
  }
  started_ = true;
  browser_view_->browser()->GetTabStripModel()->AddObserver(this);
  if (auto* state = tabs::VerticalTabStripStateController::From(
          browser_view_->browser())) {
    mode_subscription_ = state->RegisterOnModeChanged(base::BindRepeating(
        &KoanSidebarTabsController::OnModeChanged, base::Unretained(this)));
  }
  // Zen's "Show New Tab Button on Tab List" and "Move the new tab button to
  // the top", from Koan's settings.
  pref_change_registrar_.Init(
      browser_view_->GetProfile()->GetOriginalProfile()->GetPrefs());
  for (const char* pref :
       {prefs::kShowNewTabVertical, prefs::kShowNewTabButtonTop}) {
    pref_change_registrar_.Add(
        pref, base::BindRepeating(&KoanSidebarTabsController::UpdateNewTabRow,
                                  base::Unretained(this)));
  }
  InstallRows();
}

void KoanSidebarTabsController::OnBrowserViewDestroying() {
  mode_subscription_ = {};
  pref_change_registrar_.RemoveAll();
  if (started_) {
    browser_view_->browser()->GetTabStripModel()->RemoveObserver(this);
    started_ = false;
  }
  if (region_) {
    region_->RemovePreTargetHandler(this);
    region_ = nullptr;
  }
  if (rows_) {
    rows_observation_.RemoveAllObservations();
    // Never deleted here: left to their parent, which deletes them in order.
    // A Space's group view drops its animating layout manager before its
    // children; the tab strip deletes its children after the tab list's
    // group views (TabCollectionNode::Deinitialize() runs first), whose
    // layout maps may still name the rows from when they were in them.
    // Deleted now, the rows would dangle in those maps (the closing widget
    // no longer recomputes layouts). Inert meanwhile: they call into this
    // controller.
    for (KoanSidebarTabRowsView* rows :
         {std::exchange(rows_, nullptr), std::exchange(end_rows_, nullptr)}) {
      rows->SetCanProcessEventsWithinSubtree(false);
      rows->SetFocusBehavior(views::View::FocusBehavior::NEVER);
    }
  }
}

void KoanSidebarTabsController::OnModeChanged(
    tabs::VerticalTabStripStateController* state) {
  // BrowserView rebuilds the tab strip in its own callback for this change;
  // add the rows once it has.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&KoanSidebarTabsController::InstallRows,
                                weak_factory_.GetWeakPtr()));
}

TabStripView* KoanSidebarTabsController::GetVerticalTabStrip() const {
  TabStripRegionView* region = browser_view_->tab_strip_view();
  if (!region || !views::IsViewClass<VerticalTabStripRegionView>(region)) {
    return nullptr;
  }
  return views::AsViewClass<TabStripView>(region->GetTabStripView());
}

void KoanSidebarTabsController::InstallRows() {
  if (rows_ || !started_) {
    return;
  }
  TabStripView* strip = GetVerticalTabStrip();
  if (!strip) {
    return;
  }
  TabStripRegionView* region = browser_view_->tab_strip_view();
  rows_ = strip->AddChildViewAt(
      std::make_unique<KoanSidebarTabRowsView>(
          base::BindRepeating(&KoanSidebarTabsController::OpenNewTab,
                              base::Unretained(this)),
          base::BindRepeating(&KoanSidebarTabsController::ClearUnpinnedTabs,
                              base::Unretained(this)),
          base::BindRepeating(&KoanSidebarTabsController::GetClearTooltip,
                              base::Unretained(this))),
      RowsIndexInStrip(strip));
  end_rows_ = strip->AddChildView(
      std::make_unique<KoanSidebarTabRowsView>(base::BindRepeating(
          &KoanSidebarTabsController::OpenNewTab, base::Unretained(this))));
  // The rows go with the tab strip, which upstream rebuilds when the window
  // switches between vertical and horizontal tabs, or with the Space's tab
  // group view.
  rows_observation_.AddObservation(rows_);
  rows_observation_.AddObservation(end_rows_);
  UpdateClearRow();
  UpdateNewTabRow();
  UpdateRowsHost();

  // The region outlives its tab strip. It notifies itself (not its children)
  // when the pointer enters or leaves it; Zen reveals Clear while it is
  // inside.
  if (!region_) {
    region_ = region;
    region_->AddPreTargetHandler(this);
  }

  for (views::View* child : strip->parent()->children()) {
    // Zen has no line under the URL bar; the separator above the tabs is
    // the Clear row's.
    if (child->GetClassName() == "FrameSeparator") {
      child->SetVisible(false);
    }
    // Zen has no "+" button below the tabs: the New Tab row takes its place.
    // Keep its container: it is the flexible spacer that pushes the
    // workspace switcher to the bottom of the sidebar.
    if (child->GetClassName() != "VerticalTabStripBottomContainer") {
      continue;
    }
    for (views::View* button : child->children()) {
      if (button->GetClassName() == "NewTabButton") {
        button->SetVisible(false);
      }
    }
  }
}

// static
size_t KoanSidebarTabsController::RowsIndexInStrip(const TabStripView* strip) {
  // After the pinned tabs and their separator, so focus moves through them
  // in order.
  return strip->GetIndexOf(strip->GetTabsSeparator())
             .value_or(strip->children().size() - 1) +
         1;
}

void KoanSidebarTabsController::ScheduleUpdateRowsHost() {
  if (rows_host_update_pending_ || !rows_) {
    return;
  }
  // Not from inside the model's notifications: the tab strip's views follow
  // the model in their own observers.
  rows_host_update_pending_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&KoanSidebarTabsController::UpdateRowsHost,
                                weak_factory_.GetWeakPtr()));
}

void KoanSidebarTabsController::UpdateRowsHost() {
  rows_host_update_pending_ = false;
  MoveRowsTo(browser_view_->browser()->GetTabStripModel()->GetFocusedGroup());
}

void KoanSidebarTabsController::MoveRowsTo(
    std::optional<tab_groups::TabGroupId> space) {
  TabStripView* strip = rows_ ? GetVerticalTabStrip() : nullptr;
  // Not while the window closes (its last tab closing changes the focused
  // Space): a closed widget doesn't recompute layouts, so the group view the
  // rows leave would keep them in its animating layout manager's maps.
  if (!strip || !strip->GetWidget() || strip->GetWidget()->IsClosed()) {
    return;
  }
  TabGroupView* group = SpaceTabsView(strip, space);
  views::View* host = group ? static_cast<views::View*>(group) : strip;
  views::View* parent = rows_->parent();
  if (parent == host) {
    if (group) {
      PlaceRowsInFocusList(rows_, end_rows_, group);
    }
    return;
  }
  // Moved, not rebuilt: the Clear button keeps its state.
  std::unique_ptr<KoanSidebarTabRowsView> rows =
      parent->RemoveChildViewT(rows_.get());
  std::unique_ptr<KoanSidebarTabRowsView> end_rows =
      parent->RemoveChildViewT(end_rows_.get());
  if (auto* old_group = views::AsViewClass<TabGroupView>(parent)) {
    ForgetRows(old_group);
  }
  rows_ = host == strip
              ? strip->AddChildViewAt(std::move(rows), RowsIndexInStrip(strip))
              : host->AddChildView(std::move(rows));
  end_rows_ = host->AddChildView(std::move(end_rows));
  // Shown with the tab list (hidden while Zen's Create-a-Space form takes
  // its place).
  for (KoanSidebarTabRowsView* view : {rows_.get(), end_rows_.get()}) {
    view->SetVisible(host != strip ||
                     strip->unpinned_tabs_scroll_view()->GetVisible());
  }
  if (group) {
    PlaceRowsInFocusList(rows_, end_rows_, group);
  }
}

void KoanSidebarTabsController::ScheduleUpdateClearRow() {
  if (clear_row_update_pending_ || !rows_) {
    return;
  }
  clear_row_update_pending_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&KoanSidebarTabsController::UpdateClearRow,
                                weak_factory_.GetWeakPtr()));
}

void KoanSidebarTabsController::UpdateClearRow() {
  clear_row_update_pending_ = false;
  if (!rows_) {
    return;
  }
  const TabStripModel* model = browser_view_->browser()->GetTabStripModel();
  const std::vector<tabs::TabInterface*> unpinned =
      KoanShortcutController::UnpinnedTabsForClear(model);
  const size_t closable = static_cast<size_t>(
      std::ranges::count_if(unpinned, [model](tabs::TabInterface* tab) {
        return KoanShortcutController::IsClosableByClear(model, tab);
      }));
  // The line separates the pinned from the listed unpinned tabs: in the "all
  // tabs" view those include the workspaces' tabs, which Clear leaves alone,
  // so it may have nothing to clear. (In a workspace the listed tabs are the
  // ones Clear considers.)
  bool listed = !unpinned.empty();
  if (!listed && !model->GetFocusedGroup()) {
    for (const tabs::TabInterface* tab : *model) {
      if (!IsPinnedForUser(tab) && !IsEmptyTab(tab)) {
        listed = true;
        break;
      }
    }
  }
  // Also while compact mode hides the sidebar (upstream's "collapsed"
  // state): its reveal shows the whole sidebar, Clear included, as Zen's
  // does. (Zen hides Clear only in its icons-only sidebar, which Koan's
  // sidebar doesn't have: koan::OwnsSidebar().)
  rows_->clear_row()->SetVisible(listed);
  rows_->clear_row()->button()->SetVisible(!unpinned.empty());
  // Zen's arrow: Clear closes every unpinned tab, either because all can be
  // closed or because none can (then it closes them all).
  rows_->clear_row()->button()->SetShowIcon(closable == unpinned.size() ||
                                            closable == 0);
}

void KoanSidebarTabsController::SetNewTabSelected(bool selected) {
  if (rows_) {
    rows_->new_tab_row()->SetSelected(selected);
    end_rows_->new_tab_row()->SetSelected(selected);
  }
  // The current tab's pill goes (or comes back) with it. The tab rows are
  // in the sidebar's region, each painting itself.
  if (region_) {
    const auto repaint = [](auto& self, views::View* view) -> void {
      view->SchedulePaint();
      for (views::View* child : view->children()) {
        self(self, child);
      }
    };
    repaint(repaint, region_);
  }
}

void KoanSidebarTabsController::UpdateNewTabRow() {
  const PrefService* prefs = pref_change_registrar_.prefs();
  if (!rows_ || !prefs) {
    return;
  }
  const bool shown = prefs->GetBoolean(prefs::kShowNewTabVertical);
  const bool top = prefs->GetBoolean(prefs::kShowNewTabButtonTop);
  rows_->new_tab_row()->SetVisible(shown && top);
  end_rows_->new_tab_row()->SetVisible(shown && !top);
}

void KoanSidebarTabsController::OpenNewTab() {
  // Zen's replace-newtab: the URL bar instead of a tab.
  if (KoanBrowserViewController* controller =
          KoanBrowserViewController::From(browser_view_);
      controller && controller->url_bar()->OpenForNewTab()) {
    return;
  }
  // With the New Tab row on top, Zen puts the tab at the top of the space,
  // else at its end.
  TabStripModel* model = browser_view_->browser()->GetTabStripModel();
  const std::optional<tab_groups::TabGroupId> workspace =
      model->GetFocusedGroup();
  const bool top =
      pref_change_registrar_.prefs()->GetBoolean(prefs::kShowNewTabButtonTop);
  int index = top ? model->IndexOfFirstNonPinnedTab() : model->count();
  if (workspace && model->group_model()->ContainsTabGroup(*workspace)) {
    const gfx::Range tabs =
        model->group_model()->GetTabGroup(*workspace)->ListTabs();
    index = static_cast<int>(top ? tabs.start() : tabs.end());
  }
  chrome::AddTabAt(browser_view_->browser(), GURL(), index,
                   /*foreground=*/true, workspace);
}

std::u16string KoanSidebarTabsController::GetClearTooltip() const {
  std::u16string tooltip = u"Close all unpinned tabs";
  if (KoanBrowserViewController* controller =
          KoanBrowserViewController::From(browser_view_)) {
    if (const std::optional<ui::Accelerator> accelerator =
            controller->shortcuts()->GetAccelerator(
                shortcuts::Action::kCloseUnpinnedTabs)) {
      tooltip += u" (" + accelerator->GetShortcutText() + u")";
    }
  }
  return tooltip;
}

void KoanSidebarTabsController::ClearUnpinnedTabs() {
  if (KoanBrowserViewController* controller =
          KoanBrowserViewController::From(browser_view_)) {
    controller->shortcuts()->CloseUnpinnedTabs();
  }
}

void KoanSidebarTabsController::ShowTabsClosedToast() {
  if (!features::IsSidebarEnabled()) {
    return;
  }
  KoanBrowserViewController* controller =
      KoanBrowserViewController::From(browser_view_);
  if (!controller) {
    return;
  }
  const std::u16string undo = ShortcutText(ui::VKEY_T, ui::EF_SHIFT_DOWN);
  controller->toast()->Show(u"Tabs Closed! Use", undo, u"to undo.",
                            u"Tabs closed. Use " + undo + u" to undo.");
}

void KoanSidebarTabsController::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  ScheduleUpdateClearRow();
  // A Space's group view comes and goes with its tabs.
  ScheduleUpdateRowsHost();
  // Z50: a tab drag moving the tab to another slot ticks the trackpad.
  if (change.type() == TabStripModelChange::kMoved &&
      TabDragController::IsActive() && ++drag_moves_ > 1) {
    PlayHapticFeedback();
  }
  if (change.type() == TabStripModelChange::kRemoved) {
    for (const auto& removed : change.GetRemove()->contents) {
      tab_states_.erase(removed.tab->GetHandle().raw_value());
    }
  } else if (change.type() == TabStripModelChange::kInserted) {
    // Seeded here too, so a tab that never gets a full change (a restored,
    // never loaded one) has a state to compare with.
    for (const auto& inserted : change.GetInsert()->contents) {
      tab_states_[inserted.tab->GetHandle().raw_value()] =
          RowStateOf(inserted.tab);
    }
  }
}

void KoanSidebarTabsController::OnTabGroupFocusChanged(
    std::optional<tab_groups::TabGroupId> new_focused_group_id,
    std::optional<tab_groups::TabGroupId> old_focused_group_id) {
  UpdateClearRow();
  // Each Space has its own pinned tabs: the rows go to the new Space at
  // once, so it never shows a frame without them (its group view exists
  // already). The posted pass re-checks once the views have caught up.
  MoveRowsTo(new_focused_group_id);
  ScheduleUpdateRowsHost();
}

// static
KoanSidebarTabsController::TabRowState KoanSidebarTabsController::RowStateOf(
    const tabs::TabInterface* tab) {
  content::WebContents* contents = tab->GetContents();
  return {.empty = IsEmptyTab(tab),
          .pinned = IsPinnedForUser(tab),
          .audible = contents && contents->IsCurrentlyAudible()};
}

void KoanSidebarTabsController::OnTabChangedAt(tabs::TabInterface* tab,
                                               TabChangeType change_type) {
  if (change_type != TabChangeType::kAll) {
    return;
  }
  // This runs for every title, icon and load change of every tab: only a
  // change of what the sidebar shows of the tab needs work (or a tab not
  // seen before).
  const TabRowState state = RowStateOf(tab);
  const auto [known, added] =
      tab_states_.try_emplace(tab->GetHandle().raw_value(), state);
  const TabRowState before = known->second;
  known->second = state;
  if (!added && before == state) {
    return;
  }
  // A tab starting or stopping to play sound changes what Clear keeps; so
  // do pinning it in place and the empty tab.
  ScheduleUpdateClearRow();
  // Pinning in place also moves the rows in the focus order.
  if (added || before.pinned != state.pinned) {
    ScheduleUpdateRowsHost();
  }
  // A Space's only tab showing a page, or an empty one, shows or hides its
  // row (IsEmptyTab()); the layouts are not told by the tab's URL. An
  // unknown tab (e.g. restored without a load) is laid out once, so a row
  // hidden for a mark that is gone shows.
  if ((added || before.empty != state.empty) && region_) {
    // The tab's own view: the invalidation goes up to the group view, whose
    // layout shows or hides the row, and the strip lays out once. (Each
    // view's invalidation lays out the whole strip again: invalidating
    // every view took minutes with thousands of tabs, #674.)
    const auto find = [tab](auto& self, views::View* view) -> views::View* {
      if (const auto* tab_view = views::AsViewClass<TabView>(view)) {
        return tab_view->GetTabInterface() == tab ? view : nullptr;
      }
      for (views::View* child : view->children()) {
        if (views::View* found = self(self, child)) {
          return found;
        }
      }
      return nullptr;
    };
    views::View* tab_view = find(find, region_);
    (tab_view ? tab_view : region_.get())->InvalidateLayout();
  }
}

void KoanSidebarTabsController::OnTabPinnedStateChanged(tabs::TabInterface* tab,
                                                        int index) {
  ScheduleUpdateClearRow();
}

void KoanSidebarTabsController::OnMouseEvent(ui::MouseEvent* event) {
  if (event->type() == ui::EventType::kMousePressed) {
    OnSidebarPressed(event);
    return;
  }
  if (event->type() == ui::EventType::kMouseReleased) {
    OnSidebarReleased(event);
  }
#if BUILDFLAG(IS_LINUX)
  if (empty_space_press_) {
    if (event->type() == ui::EventType::kMouseDragged) {
      OnEmptySpaceDragged(event);
      return;
    }
    if (event->type() == ui::EventType::kMouseReleased) {
      empty_space_press_.reset();
    }
  }
#endif
  // Upstream's drag (to another window): Koan's own holds the sidebar
  // itself (koan_tab_drag.h).
  if (event->type() == ui::EventType::kMouseDragged &&
      IsUpstreamTabDragRunning()) {
    if (KoanBrowserViewController* controller =
            KoanBrowserViewController::From(browser_view_)) {
      controller->compact_mode()->HoldSidebarForTabDrag();
    }
    return;
  }
  if (!rows_ || event->target() != region_.get()) {
    return;
  }
  if (event->type() == ui::EventType::kMouseEntered) {
    rows_->clear_row()->button()->SetSidebarHovered(true);
  } else if (event->type() == ui::EventType::kMouseExited) {
    rows_->clear_row()->button()->SetSidebarHovered(false);
  }
}

void KoanSidebarTabsController::OnKeyEvent(ui::KeyEvent* event) {
  auto* region = views::AsViewClass<VerticalTabStripRegionView>(region_.get());
  auto* target = static_cast<views::View*>(event->target());
  if (!region || !target || !features::IsSidebarEnabled() ||
      event->type() != ui::EventType::kKeyPressed ||
      (event->flags() & (ui::EF_SHIFT_DOWN | ui::EF_CONTROL_DOWN |
                         ui::EF_ALT_DOWN | ui::EF_COMMAND_DOWN)) ||
      !views::IsViewClass<views::ResizeArea>(target) ||
      target->parent() != region || !target->HasFocus() ||
      region->width() <= 0 || region->width() > kSidebarMinWidth) {
    return;
  }
  // The key that narrows the sidebar: Left for one on the left, Right for one
  // on the right, the other way round in a right-to-left UI (upstream's
  // VerticalTabStripRegionView::OnKeyPressed()).
  const bool on_right = IsSidebarOnRight(browser_view_);
  const ui::KeyboardCode narrow =
      base::i18n::IsRTL() == on_right ? ui::VKEY_LEFT : ui::VKEY_RIGHT;
  if (event->key_code() != narrow) {
    return;
  }
  // The keyboard goes back to the page first: the edge is about to hide with
  // the sidebar, and the focus manager would move on to the URL pill and
  // open the URL bar.
  if (content::WebContents* contents = browser_view_->browser()
                                           ->GetTabStripModel()
                                           ->GetActiveWebContents()) {
    contents->Focus();
  }
  // To the snap width, through upstream's resize as a drag ends there.
  // (OnResize() turns the amount round for a sidebar on the right.)
  const int narrow_by =
      SidebarCollapseSnapWidth(tabs::kVerticalTabStripCollapseSnapWidth) -
      region->width();
  region->OnResize(on_right ? -narrow_by : narrow_by, /*done_resizing=*/true);
  event->SetHandled();
}

void KoanSidebarTabsController::OnSidebarPressed(ui::MouseEvent* event) {
  // (A tab drag starts with a press.)
  drag_moves_ = 0;
  resize_area_press_.reset();
#if BUILDFLAG(IS_LINUX)
  empty_space_press_.reset();
#endif
  auto* region = views::AsViewClass<VerticalTabStripRegionView>(region_.get());
  auto* target = static_cast<views::View*>(event->target());
  if (!region || !target || !features::IsSidebarEnabled()) {
    return;
  }
  const bool double_click =
      event->IsOnlyLeftMouseButton() && event->GetClickCount() == 2;
  // The splitter: back to Zen's default width (its dblclick on
  // #zen-sidebar-splitter), through upstream's own resize, which saves it.
  if (views::IsViewClass<views::ResizeArea>(target) &&
      target->parent() == region) {
    if (double_click) {
      // (OnResize() turns the amount round for a sidebar on the right.)
      const int widen = prefs::kSidebarDefaultWidth - region->width();
      region->OnResize(IsSidebarOnRight(browser_view_) ? -widen : widen,
                       /*done_resizing=*/true);
      event->SetHandled();
    } else if (event->IsOnlyLeftMouseButton()) {
      resize_area_press_ = event->root_location();
    }
    return;
  }
  // (A press a view turns down comes here again for each of its parents,
  // see IsSidebarEmptySpace().)
  if (!IsSidebarEmptySpace(region->GetTabStripView(), region,
                           views::View::ConvertPointToTarget(
                               target, region, event->location()))) {
    return;
  }
  if (double_click || event->IsOnlyMiddleMouseButton()) {
    OpenNewTab();
    event->SetHandled();
    return;
  }
#if BUILDFLAG(IS_MAC)
  // Zen's draggable sidebar: the empty space moves the window, as caption
  // would. From a posted task, as Koan's page drag (koan_window_drag.cc):
  // AppKit may run the move in a nested loop.
  if (event->IsOnlyLeftMouseButton()) {
    event->SetHandled();
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<KoanSidebarTabsController> self) {
                         if (self && self->browser_view_->GetWidget()) {
                           StartNativeWindowMove(self->browser_view_);
                         }
                       },
                       weak_factory_.GetWeakPtr()));
  }
#elif BUILDFLAG(IS_LINUX)
  // Zen's draggable sidebar: the empty space is client area on Linux too
  // (IsSidebarClientArea()), so that its double and middle clicks come here
  // and not to the frame, which would maximise the window. A drag from it
  // then moves the window, as the title bar's would. Taking the press also
  // keeps its view the press handler, so that RootView leaves a second
  // press its double-click flag.
  if (event->IsOnlyLeftMouseButton()) {
    event->SetHandled();
    empty_space_press_ = event->root_location();
  }
#endif
}

void KoanSidebarTabsController::OnSidebarReleased(ui::MouseEvent* event) {
  const std::optional<gfx::Point> press = std::exchange(resize_area_press_, {});
  auto* target = static_cast<views::View*>(event->target());
  if (!press || !region_ || !target ||
      !views::IsViewClass<views::ResizeArea>(target) ||
      target->parent() != region_.get() ||
      views::View::ExceededDragThreshold(event->root_location() - *press)) {
    return;
  }
  // Upstream's VerticalTabStripRegionView::OnKeyPressed() resizes while the
  // edge has the focus. (FocusManager doesn't ask whether the view takes the
  // focus from a click; RequestFocus() would turn ACCESSIBLE_ONLY down.)
  if (views::FocusManager* focus_manager = target->GetFocusManager()) {
    focus_manager->SetFocusedView(target);
  }
}

#if BUILDFLAG(IS_LINUX)
void KoanSidebarTabsController::OnEmptySpaceDragged(ui::MouseEvent* event) {
  event->SetHandled();
  // Un-snapping a maximized window takes a firmer gesture, as from the page
  // (koan_window_drag.cc).
  const float threshold = IsWindowSnapped(browser_view_)
                              ? kWindowDragSnappedThreshold
                              : kWindowDragThreshold;
  const gfx::Vector2d moved = event->root_location() - *empty_space_press_;
  if (std::hypot(moved.x(), moved.y()) < threshold) {
    return;
  }
  empty_space_press_.reset();
  // From a posted task, as Koan's page drag: on Wayland the move releases
  // the pressed buttons at once, and that release would be dispatched inside
  // this drag's. Ending the widget's capture first ends RootView's press (on
  // X11 the release goes to the window manager).
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<KoanSidebarTabsController> self,
                        const gfx::Point& point) {
                       views::Widget* widget =
                           self ? self->browser_view_->GetWidget() : nullptr;
                       if (!widget) {
                         return;
                       }
                       widget->ReleaseCapture();
                       StartWindowManagerMove(widget, point);
                     },
                     weak_factory_.GetWeakPtr(), event->root_location()));
}
#endif

void KoanSidebarTabsController::OnViewIsDeleting(views::View* observed_view) {
  // The tab strip or the Space's group view, and the rows with it, is going
  // away. A new tab strip gets new rows in OnModeChanged(); the Space that
  // takes a closed Space's place gets them here.
  // Both rows are in the same parent, so both go.
  rows_observation_.RemoveAllObservations();
  rows_ = nullptr;
  end_rows_ = nullptr;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&KoanSidebarTabsController::InstallRows,
                                weak_factory_.GetWeakPtr()));
}

}  // namespace koan
