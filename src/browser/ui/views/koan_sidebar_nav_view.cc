// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_sidebar_nav_view.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/page_info/page_info_bubble_specification.h"
#include "chrome/browser/ui/views/page_info/page_info_bubble_view.h"
#include "chrome/browser/ui/views/permissions/chip/permission_chip_view.h"
#include "chrome/browser/ui/views/permissions/chip/permission_dashboard_view.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "components/url_formatter/url_formatter.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/ui/color/koan_color_id.h"
#include "koan/browser/ui/vector_icons/koan_icon_sizes.h"
#include "koan/browser/ui/vector_icons/vector_icons.h"
#include "koan/browser/ui/views/koan_blank_page.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_compact_mode.h"
#include "koan/browser/ui/views/koan_compact_mode_controller.h"
#include "koan/browser/ui/views/koan_sidebar_extensions.h"
#include "koan/browser/ui/views/koan_sidebar_header.h"
#include "koan/browser/ui/views/koan_sidebar_metrics.h"
#include "koan/browser/ui/views/koan_site_panel_actions.h"
#include "koan/browser/ui/views/koan_space_extensions.h"
#include "koan/browser/ui/views/koan_url_bar_controller.h"
#include "koan/browser/ui/views/koan_url_pill_buttons.h"
#if BUILDFLAG(IS_LINUX)
#include "koan/browser/ui/views/koan_app_menu_button.h"
#endif
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image_skia_operations.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/button_controller.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/view_utils.h"
#include "url/gurl.h"

namespace koan {

namespace {

// Zen's back / forward / reload in the sidebar's top row (zen-mac-spec.md
// 2.3, measured on Zen 1.24b): 31x29, side by side with no gap (31pt apart).
constexpr gfx::Size kButtonSize(31, 29);
// Gap between the navigation buttons and what's before them in the row.
constexpr int kTrailingGap = 4;

std::u16string DisplayUrl(content::WebContents* contents, Profile* profile) {
  if (!contents) {
    return std::u16string();
  }
  // about:blank or a new tab page (also one served from the search engine,
  // e.g. google.com's), Zen's empty tab included, shows Zen's placeholder.
  if (IsBlankPage(contents, profile)) {
    return std::u16string();
  }
  const GURL& url = contents->GetVisibleURL();
  if (url.SchemeIsHTTPOrHTTPS() && url.has_host()) {
    // Zen shows just the site in the sidebar.
    return base::UTF8ToUTF16(url_formatter::StripWWW(std::string(url.host())));
  }
  return url_formatter::FormatUrl(url);
}

bool IsTrailingView(const views::View* view) {
  return views::IsViewClass<KoanSidebarNavButtons>(view);
}

}  // namespace

void LayoutSidebarHeaderTrailingViews(const views::View* host,
                                      views::ProposedLayout& layout,
                                      int right,
                                      int center_y) {
  // Whatever is already laid out on this row, to the left, limits how far
  // left we can go.
  int min_left = 0;
  for (const views::ChildLayout& child : layout.child_layouts) {
    if (child.visible && child.bounds.right() <= right &&
        child.bounds.y() <= center_y && child.bounds.bottom() >= center_y) {
      min_left = std::max(min_left, child.bounds.right() + kTrailingGap);
    }
  }
  for (views::View* child : host->children()) {
    if (!IsTrailingView(child)) {
      continue;
    }
    const gfx::Size size = child->GetPreferredSize();
    const gfx::Rect bounds(right - size.width(), center_y - size.height() / 2,
                           size.width(), size.height());
    const bool fits = bounds.x() >= min_left;
    layout.child_layouts.emplace_back(child, fits, bounds);
    if (fits) {
      right = bounds.x() - kTrailingGap;
    }
  }
}

bool IsOnSidebarHeaderView(const views::View* region, const gfx::Point& point) {
  // The rows of the region (the top row among them), then their trailing
  // views: the ones LayoutSidebarHeaderTrailingViews() placed.
  for (const views::View* row : region->children()) {
    if (!row->GetVisible() ||
        !row->HitTestPoint(
            views::View::ConvertPointToTarget(region, row, point))) {
      continue;
    }
    for (const views::View* child : row->children()) {
      if (IsTrailingView(child) && child->GetVisible() &&
          child->HitTestPoint(
              views::View::ConvertPointToTarget(region, child, point))) {
        return true;
      }
    }
  }
  return false;
}

bool ShowsExpandedSidebarHeader(const views::View* host) {
  const views::Widget* widget = host->GetWidget();
  const BrowserView* browser_view =
      widget ? views::AsViewClass<BrowserView>(widget->client_view()) : nullptr;
  return browser_view && IsCompactModeActive(browser_view);
}

int GetSidebarHeaderTrailingWidth(const views::View* host) {
  int width = 0;
  for (const views::View* child : host->children()) {
    if (IsTrailingView(child)) {
      width += child->GetPreferredSize().width() + kTrailingGap;
    }
  }
  return width;
}

void MirrorSidebarHeaderLayout(const views::View* host,
                               views::ProposedLayout& layout,
                               int width) {
  if (!IsSidebarOnRight(host)) {
    return;
  }
  for (views::ChildLayout& child : layout.child_layouts) {
    child.bounds.set_x(width - child.bounds.right());
  }
}

bool AlignsAppMenuWithLeadingEdge(const views::View* button) {
#if BUILDFLAG(IS_LINUX)
  return views::IsViewClass<KoanAppMenuButton>(button) &&
         !IsSidebarOnRight(button);
#else
  return false;
#endif
}

KoanSidebarNavButtons::KoanSidebarNavButtons(BrowserView* browser_view)
    : browser_view_(browser_view) {
  SetOrientation(views::BoxLayout::Orientation::kHorizontal);
  SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
  BrowserWindowInterface* browser = browser_view_->browser();
  const auto nav_button = [&](const gfx::VectorIcon& icon, int command,
                              std::u16string name) {
    auto button = views::CreateVectorImageButtonWithNativeTheme(
        base::BindRepeating(
            [](BrowserWindowInterface* browser, int command) {
              chrome::ExecuteCommand(browser, command);
            },
            base::Unretained(browser), command),
        icon, kToolbarIconSize);
    button->SetTooltipText(name);
    button->GetViewAccessibility().SetName(name);
    button->SetPreferredSize(kButtonSize);
    return AddChildView(std::move(button));
  };
#if BUILDFLAG(IS_LINUX)
  // Zen's app menu button, first in its top row (order -2 in
  // vertical-tabs.css): the hidden toolbar's ⋮ is the only other way to
  // Chromium's app menu, and its Exit. macOS has the menu bar instead, where
  // Zen hides the button too (zen.view.mac.show-three-dot-menu).
  AddChildView(std::make_unique<KoanAppMenuButton>(browser_view_))
      ->SetPreferredSize(kButtonSize);
#endif
  back_ = nav_button(vector_icons::kBackArrowChromeRefreshOldIcon, IDC_BACK,
                     u"Back");
  forward_ = nav_button(vector_icons::kForwardArrowChromeRefreshOldIcon,
                        IDC_FORWARD, u"Forward");
  nav_button(vector_icons::kReloadChromeRefreshOldIcon, IDC_RELOAD, u"Reload");

  chrome::AddCommandObserver(browser, IDC_BACK, this);
  chrome::AddCommandObserver(browser, IDC_FORWARD, this);
  back_->SetEnabled(chrome::IsCommandEnabled(browser, IDC_BACK));
  forward_->SetEnabled(chrome::IsCommandEnabled(browser, IDC_FORWARD));
}

KoanSidebarNavButtons::~KoanSidebarNavButtons() {
  BrowserWindowInterface* browser = browser_view_->browser();
  chrome::RemoveCommandObserver(browser, IDC_BACK, this);
  chrome::RemoveCommandObserver(browser, IDC_FORWARD, this);
}

void KoanSidebarNavButtons::EnabledStateChangedForCommand(int id,
                                                          bool enabled) {
  if (id == IDC_BACK) {
    back_->SetEnabled(enabled);
  } else if (id == IDC_FORWARD) {
    forward_->SetEnabled(enabled);
  }
}

BEGIN_METADATA(KoanSidebarNavButtons)
END_METADATA

// The URL pill, a button: pressing it (anywhere but its buttons) edits the
// address; hovering it (or its buttons) lightens it (Zen's #urlbar:hover
// .urlbar-background) and shows the copy button.
class KoanUrlPill : public views::Button {
  METADATA_HEADER(KoanUrlPill, views::Button)

 public:
  KoanUrlPill(PressedCallback on_press,
              base::RepeatingCallback<void(bool)> on_hover)
      : views::Button(std::move(on_press)), on_hover_(std::move(on_hover)) {
    SetNotifyEnterExitOnChild(true);
    UpdateBackground();
  }

  bool GetHovered() const { return hovered_; }

  // views::Button:
  void OnMouseEntered(const ui::MouseEvent& event) override {
    views::Button::OnMouseEntered(event);
    SetHovered(true);
  }
  void OnMouseExited(const ui::MouseEvent& event) override {
    views::Button::OnMouseExited(event);
    SetHovered(false);
  }

 private:
  void SetHovered(bool hovered) {
    if (hovered_ == hovered) {
      return;
    }
    hovered_ = hovered;
    UpdateBackground();
    on_hover_.Run(hovered);
  }

  // A fill only, no border or shadow (Zen's .urlbar-background).
  void UpdateBackground() {
    SetBackground(views::CreateRoundedRectBackground(
        hovered_ ? kColorKoanUrlPillHovered : kColorKoanUrlPill,
        UrlPillCornerRadius()));
  }

  base::RepeatingCallback<void(bool)> on_hover_;
  bool hovered_ = false;
};

BEGIN_METADATA(KoanUrlPill)
ADD_READONLY_PROPERTY_METADATA(bool, Hovered)
END_METADATA

// The pill's identity button (Zen's #identity-icon-box): the page's favicon,
// or the magnifier. A plain image button: views'
// CreateVectorImageButtonWithNativeTheme() puts its vector icon back in every
// state on each theme change (a compact mode toggle, a look or Space colour
// change), so a page's favicon became the magnifier until the next
// navigation (#349), and the hovered and pressed states always showed it.
class KoanSiteButton : public views::ImageButton {
  METADATA_HEADER(KoanSiteButton, views::ImageButton)

 public:
  explicit KoanSiteButton(PressedCallback callback)
      : views::ImageButton(std::move(callback)) {
    views::ConfigureVectorImageButton(this);
  }

  // The favicon, or (null) the magnifier. Only the normal state's image:
  // hovered and pressed show it too.
  void SetIcon(const ui::ImageModel& favicon) {
    SetImageModel(views::Button::STATE_NORMAL,
                  !favicon.IsEmpty()
                      ? favicon
                      : ui::ImageModel::FromVectorIcon(
                            kKoanUrlbarSearchGlassIcon,
                            kColorKoanUrlPillForeground, kUrlPillIconSize));
  }

  // views::ImageButton:
  void SetImageModel(ButtonState state,
                     const ui::ImageModel& image_model) override {
    views::ImageButton::SetImageModel(state, image_model);
    if (state == views::Button::STATE_NORMAL) {
      shows_favicon_ = !image_model.IsVectorIcon() ||
                       image_model.GetVectorIcon().vector_icon() !=
                           &kKoanUrlbarSearchGlassIcon;
    }
  }

  // Whatever set the image (for scripts/e2e/compact_single.mjs).
  bool GetShowsFavicon() const { return shows_favicon_; }

 private:
  bool shows_favicon_ = false;
};

BEGIN_METADATA(KoanSiteButton)
ADD_READONLY_PROPERTY_METADATA(bool, ShowsFavicon)
END_METADATA

KoanSidebarNavView::KoanSidebarNavView(BrowserView* browser_view)
    : browser_view_(browser_view) {
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical,
      gfx::Insets::TLBR(2, kUrlPillMargin, 8, kUrlPillMargin)));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);

  // Zen's single-toolbar URL bar: the site identity button (the favicon),
  // the site's name, then, on the sidebar's hover, the pinned extensions, the
  // copy-URL button and the site data button. Chromium's page actions (site
  // settings, install, bookmark star) are not in it.
  auto pill = std::make_unique<KoanUrlPill>(
      base::BindRepeating(&KoanSidebarNavView::FocusOmnibox,
                          base::Unretained(this)),
      base::BindRepeating(&KoanSidebarNavView::OnPillHovered,
                          base::Unretained(this)));
  auto* pill_layout = pill->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal,
      gfx::Insets::TLBR(0, kUrlPillLeadingInset, 0, kUrlPillTrailingInset),
      kUrlPillSpacing));
  pill_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);
  pill->SetPreferredSize(gfx::Size(0, kUrlPillHeight));
  // The focus ring follows the pill's corners.
  views::InstallRoundRectHighlightPathGenerator(pill.get(), gfx::Insets(),
                                                UrlPillCornerRadius());
#if BUILDFLAG(IS_MAC)
  pill->SetTooltipText(u"Search or enter address (\u2318L)");
#else
  pill->SetTooltipText(u"Search or enter address (Ctrl+L)");
#endif
  pill->GetViewAccessibility().SetDescription(u"Search or enter address");
  url_pill_ = AddChildView(std::move(pill));

  const auto pill_button = [&](views::Button::PressedCallback callback,
                               const gfx::VectorIcon& icon,
                               std::u16string name) {
    auto button = views::CreateVectorImageButtonWithNativeTheme(
        std::move(callback), icon, kUrlPillIconSize);
    button->SetTooltipText(name);
    button->GetViewAccessibility().SetName(name);
    button->SetPreferredSize(gfx::Size(kUrlPillButtonSize, kUrlPillButtonSize));
    return url_pill_->AddChildView(std::move(button));
  };
  // Zen's identity box at the start of the pill: the site's favicon, which
  // toggles the site panel at itself, as Firefox's identity popup closes when
  // its icon is clicked again; a magnifier on an empty tab. The image, and
  // when a click acts (on the press for the favicon), are set in UpdateUrl().
  auto site_button = std::make_unique<KoanSiteButton>(base::BindRepeating(
      &KoanSidebarNavView::OnSiteButtonPressed, base::Unretained(this)));
  site_button->SetPreferredSize(
      gfx::Size(kUrlPillButtonSize, kUrlPillButtonSize));
  site_button_ = url_pill_->AddChildView(std::move(site_button));

  // Something is in use (camera, microphone ...): see UpdateInUse().
  in_use_ = url_pill_->AddChildView(std::make_unique<views::ImageView>());
  in_use_->SetVisible(false);

  url_label_ = url_pill_->AddChildView(std::make_unique<views::Label>());
  url_label_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  url_label_->SetElideBehavior(gfx::ELIDE_TAIL);
  url_label_->SetFontList(
      url_label_->font_list()
          .DeriveWithSizeDelta(kUrlPillFontSize -
                               url_label_->font_list().GetFontSize())
          .DeriveWithWeight(gfx::Font::Weight::MEDIUM));
  url_label_->SetEnabledColor(kColorKoanUrlPillForeground);
  url_label_->SetAutoColorReadabilityEnabled(false);
  // The pill's tint is translucent and the sidebar's layer is not opaque:
  // no subpixel text (Label::PaintText() DCHECKs an opaque background).
  url_label_->SetSubpixelRenderingEnabled(false);
  url_label_->SetCanProcessEventsWithinSubtree(false);
  // The pill is named after the site already.
  url_label_->GetViewAccessibility().SetIsIgnored(true);
  pill_layout->SetFlexForView(url_label_, 1);
  // Zen's extension buttons, before its page actions (#73).
  extensions_ = url_pill_->AddChildView(
      std::make_unique<KoanSidebarExtensionsView>(browser_view_));
  // Zen's #zen-copy-url-button ("Copy URL"), confirmed with Zen's toast.
  copy_button_ =
      pill_button(base::BindRepeating(&CopyCurrentUrl,
                                      base::Unretained(browser_view_.get()),
                                      /*markdown=*/false),
                  kKoanLinkIcon, u"Copy URL");
  // Zen's site data button (#zen-site-data-icon-button, permissions.svg, last
  // in the pill): it toggles Zen's site panel at itself (ZenSiteDataPanel's
  // togglePanel() on #zen-unified-site-data-panel), Koan's ShowSitePanel():
  // security, permissions, cookies and site data, site settings and the
  // Extensions row (Chromium's extensions menu), under Zen's header row. Zen
  // gives the button no tooltip; Koan names it after what the panel holds.
  site_data_button_ = pill_button(
      base::BindRepeating(&KoanSidebarNavView::OnSiteDataButtonPressed,
                          base::Unretained(this)),
      kKoanPermissionsIcon, u"Site information and extensions");
  // On the press, as the toolbar's menu buttons: a press while the panel is
  // open closes it, before the panel's own close on deactivation (posted) has
  // run and the release would open it again.
  site_data_button_->button_controller()->set_notify_action(
      views::ButtonController::NotifyAction::kOnPress);
  // Its context menu: the extensions that are off in the Space's profile.
  if (base::FeatureList::IsEnabled(features::kKoanSpaceExtensions)) {
    extensions_context_menu_ =
        std::make_unique<KoanSpaceExtensionsContextMenu>(browser_view_);
    site_data_button_->set_context_menu_controller(
        extensions_context_menu_.get());
  }
  // Like Zen's (opacity 0 until the sidebar is hovered), they keep their
  // place, so Tab and screen readers reach them.
  for (views::Button* button : {copy_button_.get(), site_data_button_.get()}) {
    button->SetPaintToLayer();
    button->layer()->SetFillsBoundsOpaquely(false);
    pill_buttons_observation_.AddObservation(button);
  }
  sidebar_hover_subscription_ =
      extensions_->AddSidebarHoverCallback(base::BindRepeating(
          &KoanSidebarNavView::UpdatePillButtons, base::Unretained(this)));
  if (LocationBarView* location_bar = browser_view_->GetLocationBarView()) {
    if (PermissionDashboardView* dashboard =
            location_bar->permission_dashboard_view()) {
      chips_observation_.AddObservation(dashboard->GetIndicatorChip());
      chips_observation_.AddObservation(dashboard->GetRequestChip());
    }
  }
  UpdateInUse();

  browser_view_->browser()->GetTabStripModel()->AddObserver(this);
  pref_change_registrar_.Init(
      browser_view_->GetProfile()->GetOriginalProfile()->GetPrefs());
  pref_change_registrar_.Add(prefs::kUrlBarShowCopyUrl,
                             base::BindRepeating(&KoanSidebarNavView::UpdateUrl,
                                                 base::Unretained(this)));
  ObserveActiveTab();
}

KoanSidebarNavView::~KoanSidebarNavView() {
  browser_view_->browser()->GetTabStripModel()->RemoveObserver(this);
  // The menu goes before the button (a child, removed after this).
  if (site_data_button_) {
    site_data_button_->set_context_menu_controller(nullptr);
  }
}

void KoanSidebarNavView::OnPillHovered(bool hovered) {
  hovered_ = hovered;
  UpdatePillButtons();
}

void KoanSidebarNavView::OnViewVisibilityChanged(views::View* observed_view,
                                                 views::View* starting_view,
                                                 bool visible) {
  UpdateInUse();
}

void KoanSidebarNavView::OnViewIsDeleting(views::View* observed_view) {
  if (chips_observation_.IsObservingSource(observed_view)) {
    chips_observation_.RemoveObservation(observed_view);
  }
  if (pill_buttons_observation_.IsObservingSource(observed_view)) {
    pill_buttons_observation_.RemoveObservation(observed_view);
  }
}

void KoanSidebarNavView::OnWidgetDestroying(views::Widget* widget) {
  panel_observation_.Reset();
  panel_opener_ = nullptr;
  UpdatePillButtons();
}

void KoanSidebarNavView::UpdateInUse() {
  LocationBarView* location_bar = browser_view_->GetLocationBarView();
  PermissionDashboardView* dashboard =
      location_bar ? location_bar->permission_dashboard_view() : nullptr;
  // The indicator (in use) before a request.
  PermissionChipView* chip = nullptr;
  bool in_use = false;
  if (dashboard && dashboard->GetVisible()) {
    if (chips_observation_.IsObservingSource(dashboard->GetIndicatorChip()) &&
        dashboard->GetIndicatorChip()->GetVisible()) {
      chip = dashboard->GetIndicatorChip();
      in_use = true;
    } else if (chips_observation_.IsObservingSource(
                   dashboard->GetRequestChip()) &&
               dashboard->GetRequestChip()->GetVisible()) {
      chip = dashboard->GetRequestChip();
    }
  }
  const gfx::ImageSkia icon =
      chip ? chip->GetImage(views::Button::STATE_NORMAL) : gfx::ImageSkia();
  in_use_->SetVisible(chip && !icon.isNull());
  if (!in_use_->GetVisible()) {
    return;
  }
  // The chip's own icon (drawn for the chip's colours), in the colour of the
  // pill, red while in use.
  const ui::ColorId color =
      in_use ? static_cast<ui::ColorId>(ui::kColorAlertHighSeverity)
             : static_cast<ui::ColorId>(kColorKoanUrlPillForeground);
  in_use_->SetImage(ui::ImageModel::FromImageGenerator(
      base::BindRepeating(
          [](gfx::ImageSkia icon, ui::ColorId color,
             const ui::ColorProvider* provider) {
            return gfx::ImageSkiaOperations::CreateColorMask(
                icon, provider ? provider->GetColor(color) : SK_ColorGRAY);
          },
          icon, color),
      icon.size()));
  std::u16string tooltip = chip->GetTooltipText();
  if (tooltip.empty()) {
    tooltip = in_use ? u"Camera, microphone or location in use"
                     : u"A site wants a permission";
  }
  in_use_->SetTooltipText(tooltip);
  in_use_->GetViewAccessibility().SetName(tooltip);
}

void KoanSidebarNavView::OnViewFocused(views::View* observed_view) {
  UpdatePillButtons();
}

void KoanSidebarNavView::OnViewBlurred(views::View* observed_view) {
  UpdatePillButtons();
}

void KoanSidebarNavView::UpdatePillButtons() {
  UrlPillButtonsState state;
  state.has_page = has_page_;
  state.editing = editing_;
  state.show_copy_url =
      browser_view_->GetProfile()->GetOriginalProfile()->GetPrefs()->GetBoolean(
          prefs::kUrlBarShowCopyUrl);
  state.sidebar_hovered = extensions_->sidebar_hovered();
  state.pill_hovered = hovered_;
  state.button_focused =
      copy_button_->HasFocus() || site_data_button_->HasFocus();
  // Zen's [open] is the site data button's: the favicon's panel leaves the
  // buttons to the hover.
  state.menu_open =
      panel_observation_.IsObserving() && panel_opener_ == site_data_button_;
  const UrlPillButtons buttons = GetUrlPillButtons(state);
  copy_button_->SetVisible(buttons.copy_url);
  site_data_button_->SetVisible(buttons.extensions);
  for (views::Button* button : {copy_button_.get(), site_data_button_.get()}) {
    button->layer()->SetOpacity(buttons.revealed ? 1.0f : 0.0f);
  }
}

bool KoanSidebarNavView::ClosePanelOpenedBy(views::Button* opener) {
  if (!panel_observation_.IsObserving()) {
    return false;
  }
  const bool same = panel_opener_ == opener;
  views::Widget* panel = panel_observation_.GetSource();
  panel_observation_.Reset();
  panel_opener_ = nullptr;
  panel->Close();
  UpdatePillButtons();
  return same;
}

void KoanSidebarNavView::OnSiteDataButtonPressed() {
  // A second press closes the panel (or the extensions menu opened from its
  // Extensions row), as Zen's button toggles its panel.
  if (ClosePanelOpenedBy(site_data_button_)) {
    return;
  }
  views::Widget* panel =
      ShowSitePanel(site_data_button_.get(), /*site_pages_only=*/true);
  // Chromium's own pages (chrome://), files, extension pages and a tab whose
  // page hasn't committed yet have no site panel to show (page info is one
  // line there, with no settings or Extensions row): the extensions menu,
  // which the panel would have led to.
  if (!panel) {
    panel = extensions_->ShowExtensionsMenuAt(site_data_button_.get());
  }
  ObservePanel(panel, site_data_button_);
}

void KoanSidebarNavView::ObservePanel(views::Widget* panel,
                                      views::Button* opener) {
  if (panel) {
    panel_observation_.Observe(panel);
    panel_opener_ = opener;
  }
  UpdatePillButtons();
}

void KoanSidebarNavView::OnSitePanelExtensionsClicked(views::Button* opener) {
  views::View* anchor =
      opener->IsDrawn() ? static_cast<views::View*>(opener) : bubble_anchor();
  views::Widget* menu = extensions_->ShowExtensionsMenuAt(anchor);
  // The menu takes the panel's place: the site data button stays shown, and
  // a press on the button that opened the panel closes the menu.
  if (menu) {
    panel_observation_.Reset();
    ObservePanel(menu, opener);
  }
}

views::Button* KoanSidebarNavView::site_button() const {
  return site_button_;
}

views::View* KoanSidebarNavView::bubble_anchor() const {
  for (views::View* view :
       {static_cast<views::View*>(site_button_.get()), url_pill_.get()}) {
    if (view && view->IsDrawn() && !view->GetVisibleBounds().IsEmpty()) {
      return view;
    }
  }
  return nullptr;
}

void KoanSidebarNavView::SetEditing(bool editing) {
  if (editing_ == editing) {
    return;
  }
  editing_ = editing;
  UpdateUrl();
}

void KoanSidebarNavView::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  // A replaced tab (e.g. discarded and reloaded) can be the active one
  // without a selection change.
  if (selection.active_tab_changed() ||
      change.type() == TabStripModelChange::kReplaced) {
    ObserveActiveTab();
  }
}

void KoanSidebarNavView::OnTabChangedAt(tabs::TabInterface* tab,
                                        TabChangeType change_type) {
  // The favicon arrives after the navigation (and with it the TabUIHelper
  // callback): refresh the identity button when the active tab changes.
  if (tab &&
      tab == browser_view_->browser()->GetTabStripModel()->GetActiveTab()) {
    UpdateUrl();
  }
}

void KoanSidebarNavView::ObserveActiveTab() {
  tab_ui_subscription_ = {};
  tabs::TabInterface* tab =
      browser_view_->browser()->GetTabStripModel()->GetActiveTab();
  if (TabUIHelper* helper = tab ? TabUIHelper::From(tab) : nullptr) {
    tab_ui_subscription_ = helper->AddTabUIChangeCallback(base::BindRepeating(
        &KoanSidebarNavView::UpdateUrl, base::Unretained(this)));
  }
  UpdateUrl();
}

void KoanSidebarNavView::UpdateUrl() {
  content::WebContents* contents =
      browser_view_->browser()->GetTabStripModel()->GetActiveWebContents();
  // The tab's own profile: a Space's real profile has its own search
  // engines, whose new tab page counts as blank (#755).
  const std::u16string text = DisplayUrl(
      contents, contents
                    ? Profile::FromBrowserContext(contents->GetBrowserContext())
                    : browser_view_->GetProfile());
  // Zen's placeholder for an empty tab.
  url_label_->SetText(editing_       ? std::u16string()
                      : text.empty() ? u"Search..."
                                     : text);
  // The pill reads as the site it shows.
  url_pill_->GetViewAccessibility().SetName(
      text.empty() ? u"Search or enter address" : text);
  // Like Zen, the copy and site data buttons are only there for a page (not
  // an empty tab).
  const bool has_page = !editing_ && !text.empty();
  has_page_ = !text.empty();
  UpdatePillButtons();
  // The identity button: the page's favicon, a magnifier on an empty tab, and
  // nothing while the URL bar edits over the pill (it has its own icon).
  site_button_->SetVisible(!editing_);
  ui::ImageModel favicon;
  if (has_page) {
    tabs::TabInterface* tab =
        browser_view_->browser()->GetTabStripModel()->GetActiveTab();
    if (TabUIHelper* helper = tab ? TabUIHelper::From(tab) : nullptr) {
      favicon = helper->GetFavicon();
    }
  }
  site_button_->SetIcon(favicon);
  // The favicon acts on the press, as the site data button: a press while its
  // panel is open closes it, before the panel's own close on deactivation
  // (posted) has run and the release would open it again. The magnifier
  // keeps the release, as the pill: it moves the focus to the URL bar, which
  // hides the button.
  site_button_->button_controller()->set_notify_action(
      has_page_ ? views::ButtonController::NotifyAction::kOnPress
                : views::ButtonController::NotifyAction::kOnRelease);
  const std::u16string site_name =
      has_page ? u"Site information" : u"Search or enter address";
  site_button_->SetTooltipText(site_name);
  site_button_->GetViewAccessibility().SetName(site_name);
}

void KoanSidebarNavView::OnSiteButtonPressed() {
  // On an empty tab the magnifier edits the address, like the pill.
  if (!has_page_) {
    FocusOmnibox();
    return;
  }
  // A second press closes the panel (or the extensions menu opened from its
  // Extensions row), as Firefox's identity popup closes on its icon. A press
  // while the site data button's panel is open closes that one and opens
  // this one.
  if (ClosePanelOpenedBy(site_button_)) {
    return;
  }
  ObservePanel(ShowSitePanel(site_button_.get(), /*site_pages_only=*/false),
               site_button_);
}

void KoanSidebarNavView::FocusOmnibox() {
  if (KoanBrowserViewController* controller =
          KoanBrowserViewController::From(browser_view_)) {
    controller->url_bar()->FocusLocationInPill();
  }
}

views::Widget* KoanSidebarNavView::ShowSitePanel(views::Button* anchor,
                                                 bool site_pages_only) {
  content::WebContents* contents =
      browser_view_->browser()->GetTabStripModel()->GetActiveWebContents();
  content::NavigationEntry* entry =
      contents ? contents->GetController().GetVisibleEntry() : nullptr;
  if (!entry || entry->IsInitialEntry() || !GetWidget()) {
    return nullptr;
  }
  // The pill is in the peeked sidebar (compact mode): keep it out while the
  // bubble that points at it is open.
  if (KoanBrowserViewController* controller =
          KoanBrowserViewController::From(browser_view_)) {
    controller->compact_mode()->HoldSidebarForBubble();
  }
  PageInfoBubbleSpecification::Builder builder(
      views::BubbleAnchor(anchor), GetWidget()->GetNativeWindow(), contents,
      entry->GetVirtualURL());
  // Zen's site panel lists the extensions (#73): page info's Extensions row
  // opens Chromium's extensions menu at the button the panel points at. Page
  // info adds the row whenever this callback is set, whether or not an
  // extension can reach the site (PageInfoMainView's constructor), so the
  // menu is always one click away.
  builder.SetOnExtensionsClickedCallback(base::BindRepeating(
      &KoanSidebarNavView::OnSitePanelExtensionsClicked,
      weak_factory_.GetWeakPtr(), base::Unretained(anchor)));
  views::BubbleDialogDelegateView* bubble =
      PageInfoBubbleView::CreatePageInfoBubble(builder.Build());
  // Page info for an internal page, a file or an extension page is
  // InternalPageInfoBubbleView: one line, no settings, no Extensions row.
  if (site_pages_only && !views::IsViewClass<PageInfoBubbleView>(bubble)) {
    bubble->GetWidget()->CloseNow();
    return nullptr;
  }
  // Zen's site panel actions on top (#78).
  AddSitePanelActions(bubble, browser_view_, contents);
  bubble->GetWidget()->Show();
  return bubble->GetWidget();
}

BEGIN_METADATA(KoanSidebarNavView)
END_METADATA

}  // namespace koan
