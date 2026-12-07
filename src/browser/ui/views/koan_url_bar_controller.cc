// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// Contains material ported from Zen Browser, Copyright the Zen Browser
// contributors (https://github.com/zen-browser/desktop), MPL-2.0:
//   zen-omnibox.css, ZenUIManager.mjs (the floating URL bar card: size,
//   position, input, divider) and the zen.urlbar preferences (when the bar
//   floats)
// Koan's changes, Copyright 2026 The Koan Authors, are under the same
// licence.

#include "koan/browser/ui/views/koan_url_bar_controller.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/ui/views/tabs/dragging/tab_drag_controller.h"
#include "chrome/common/webui_url_constants.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/common/url_constants.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

#include "base/auto_reset.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/scoped_observation.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/location_bar/location_bar.h"
#include "chrome/browser/ui/omnibox/omnibox_controller.h"
#include "chrome/browser/ui/omnibox/omnibox_edit_model.h"
#include "chrome/browser/ui/omnibox/omnibox_next_features.h"
#include "chrome/browser/ui/omnibox/omnibox_popup_state_manager.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/chrome_layout_provider.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/location_bar/location_icon_view.h"
#include "chrome/browser/ui/views/omnibox/omnibox_view_views.h"
#include "chrome/browser/ui/views/omnibox/rounded_omnibox_results_frame.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "components/omnibox/browser/autocomplete_match.h"
#include "components/omnibox/browser/omnibox_client.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "components/search_engines/template_url_starter_pack_data.h"
#include "components/web_modal/web_contents_modal_dialog_manager.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "koan/browser/koan_copy_urls.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/ui/color/koan_color_id.h"
#include "koan/browser/ui/color/koan_look.h"
#include "koan/browser/ui/vector_icons/vector_icons.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_compact_mode.h"
#include "koan/browser/ui/views/koan_compact_mode_controller.h"
#include "koan/browser/ui/views/koan_glance_controller.h"
#include "koan/browser/ui/views/koan_omnibox_disposition.h"
#include "koan/browser/ui/views/koan_pinned.h"
#include "koan/browser/ui/views/koan_pinned_site.h"
#include "koan/browser/ui/views/koan_quick_window_controller.h"
#include "koan/browser/ui/views/koan_sidebar_metrics.h"
#include "koan/browser/ui/views/koan_sidebar_nav_view.h"
#include "koan/browser/ui/views/koan_sidebar_tabs_controller.h"
#include "koan/browser/ui/views/koan_site_panel_actions.h"
#include "koan/browser/ui/views/koan_space_containers.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_strip_on_share.h"
#include "koan/browser/ui/views/koan_toast.h"
#include "koan/browser/ui/views/koan_url_bar.h"
#include "koan/browser/ui/views/koan_welcome.h"
#include "koan/browser/ui/views/koan_window_glass.h"
#include "koan/common/koan_url_constants.h"
#include "third_party/metrics_proto/omnibox_event.pb.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animator.h"
#include "ui/events/event.h"
#include "ui/events/event_handler.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/shadow_value.h"
#include "ui/gfx/skia_paint_util.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/ink_drop.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/layout/layout_provider.h"
#include "ui/views/style/platform_style.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_targeter.h"
#include "ui/views/view_targeter_delegate.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace koan {

class KoanUrlBarController::DialogContentsWatch
    : public content::WebContentsObserver {
 public:
  DialogContentsWatch(content::WebContents* contents,
                      base::OnceClosure on_destroyed)
      : content::WebContentsObserver(contents),
        on_destroyed_(std::move(on_destroyed)) {}

  void WebContentsDestroyed() override {
    if (on_destroyed_) {
      std::move(on_destroyed_).Run();
    }
  }

 private:
  base::OnceClosure on_destroyed_;
};

namespace {

// A new-tab session's empty list is asked for again every 150 ms, up to ten
// times, if it has not come up.
constexpr int kZeroSuggestRetries = 10;
constexpr base::TimeDelta kZeroSuggestRetryDelay = base::Milliseconds(150);

// Whether a tab of this profile, and of the profile of `browser`'s Space
// (#743), is on `url` (ignoring the fragment), which is what Navigate()'s
// kSwitchToTab looks for.
bool HasOpenTabWithUrl(BrowserWindowInterface* browser, const GURL& url) {
  for (BrowserWindowInterface* other : GetAllBrowserWindowInterfaces()) {
    if (other->GetProfile() != browser->GetProfile()) {
      continue;
    }
    const TabStripModel* model = other->GetTabStripModel();
    for (int i = 0; i < model->count(); ++i) {
      content::WebContents* contents = model->GetWebContentsAt(i);
      if (contents->GetLastCommittedURL().EqualsIgnoringRef(url) &&
          !IsOutsideSpaceProfile(browser, contents)) {
        return true;
      }
    }
  }
  return false;
}

// Zen's zen.urlbar.wait-to-clear.
constexpr base::TimeDelta kKeepLastSearch = base::Seconds(45);

}  // namespace

// Behind the floating card, over the whole window: paints the card's shadow
// and border, and closes the URL bar on a click outside the card. Over the
// page the click only closes it (nothing opens). Elsewhere (the sidebar, a
// Space's button, the toolbar) the click also does what it does, as in Zen,
// whose floating bar is a popover with no backdrop: a click on a Space's
// button that only closed the bar left the user in the Space they were
// leaving, where their next page opened in its profile (#776).
class KoanUrlBarBackdrop : public views::View,
                           public views::ViewTargeterDelegate,
                           public views::ViewObserver {
  METADATA_HEADER(KoanUrlBarBackdrop, views::View)

 public:
  // `browser_view`: its page's container is where this takes clicks, and
  // its presses elsewhere close the bar through `on_press_elsewhere`.
  KoanUrlBarBackdrop(base::RepeatingClosure on_press,
                     base::RepeatingClosure on_press_elsewhere,
                     BrowserView* browser_view)
      : on_press_(std::move(on_press)),
        on_press_elsewhere_(std::move(on_press_elsewhere)),
        browser_view_(browser_view) {
    SetEventTargeter(std::make_unique<views::ViewTargeter>(this));
    browser_view_->AddPreTargetHandler(&press_watcher_);
    browser_view_observation_.Observe(browser_view_);
    GetViewAccessibility().SetIsIgnored(true);
    frame_border_ = AddChildView(std::make_unique<views::View>());
    frame_border_->SetCanProcessEventsWithinSubtree(false);
    frame_border_->GetViewAccessibility().SetIsIgnored(true);
    frame_border_->SetVisible(false);
  }

  // The card's bounds in this view and its corner radius. With `frame_look`
  // (the shadcn look's card, which is Chromium's suggestions frame while it
  // has suggestions) the shadow is that frame's, painted as the frame paints
  // it (RoundedOmniboxResultsFrame::SetElevation()), so the card looks the
  // same with suggestions and without; `covered`: the frame is open over the
  // card, with its own. Else Zen's shadow and outline.
  void SetCard(const gfx::Rect& card,
               float radius,
               bool frame_look,
               bool covered) {
    if (card_ == card && radius_ == radius && frame_look_ == frame_look &&
        covered_ == covered) {
      return;
    }
    if (frame_look && (radius_ != radius || !frame_look_)) {
      auto border = std::make_unique<views::BubbleBorder>(
          views::BubbleBorder::Arrow::NONE,
          views::BubbleBorder::Shadow::STANDARD_SHADOW);
      border->set_md_shadow_elevation(
          RoundedOmniboxResultsFrame::kDefaultElevation);
      border->set_rounded_corners(gfx::RoundedCornersF(radius));
      frame_border_->SetBorder(std::move(border));
    }
    card_ = card;
    radius_ = radius;
    frame_look_ = frame_look;
    covered_ = covered;
    gfx::Rect frame = card;
    frame.Inset(-RoundedOmniboxResultsFrame::GetShadowInsets());
    frame_border_->SetBoundsRect(frame);
    frame_border_->SetVisible(frame_look && !covered && !card.IsEmpty());
    SchedulePaint();
  }

  KoanUrlBarBackdrop(const KoanUrlBarBackdrop&) = delete;
  KoanUrlBarBackdrop& operator=(const KoanUrlBarBackdrop&) = delete;
  ~KoanUrlBarBackdrop() override { StopWatching(); }

  // The controller puts it on a layer of its own, which a theme change (the
  // Mode, or the system's light/dark) doesn't repaint (#564).
  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    SchedulePaint();
  }

  // views::View:
  bool OnMousePressed(const ui::MouseEvent& event) override {
    // Closing removes this view; not while it handles the event.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(FROM_HERE,
                                                             on_press_);
    return true;
  }

  // views::ViewTargeterDelegate: only over the page (the whole window if it
  // has none); elsewhere the views under it take the click.
  bool DoesIntersectRect(const views::View* target,
                         const gfx::Rect& rect) const override {
    const views::View* page =
        browser_view_ ? browser_view_->contents_container() : nullptr;
    // (macOS's immersive fullscreen puts this in the top container's widget,
    // and views can't convert a rect across widgets: the whole of it then.)
    if (!page || !page->GetVisible() || page->bounds().IsEmpty() ||
        page->GetWidget() != GetWidget()) {
      return GetLocalBounds().Intersects(rect);
    }
    return views::View::ConvertRectToTarget(page, this, page->GetLocalBounds())
        .Intersects(rect);
  }

  // views::ViewObserver: the browser view can go first (macOS's immersive
  // fullscreen puts the top container, and this, in a widget of its own).
  void OnViewIsDeleting(views::View* observed_view) override { StopWatching(); }

  // A press in the window that another view takes, outside the card (whose
  // own views keep the bar open).
  void OnPressInWindow(ui::MouseEvent* event) {
    views::View* target = static_cast<views::View*>(event->target());
    if (!target || target == this) {
      return;
    }
    // (Through the screen: in macOS's immersive fullscreen the target can be
    // in another widget.)
    gfx::Point point = event->location();
    views::View::ConvertPointToScreen(target, &point);
    views::View::ConvertPointFromScreen(this, &point);
    if (card_.Contains(point)) {
      return;
    }
    // After the press, which may have moved the focus out of the bar (and so
    // closed it) itself.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, on_press_elsewhere_);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    // (The frame's look is `frame_border_`'s.)
    if (card_.IsEmpty() || frame_look_) {
      return;
    }
    const ui::ColorProvider* colors = GetColorProvider();
    const gfx::ShadowValues shadows = {gfx::ShadowValue(
        gfx::Vector2d(0, kFloatingUrlBarShadowY), kFloatingUrlBarShadowBlur,
        colors->GetColor(kColorKoanFloatingUrlBarShadow))};
    // The shape itself, in the card's colour, is hidden under the card.
    gfx::Rect shape = card_;
    shape.Inset(-kFloatingUrlBarShadowSpread);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(colors->GetColor(kColorToolbar));
    flags.setLooper(gfx::CreateShadowDrawLooper(shadows));
    {
      // Only the shadow, outside the card: a glass card blurs what is under
      // it, which must be the page, not this shape.
      gfx::ScopedCanvas scoped(canvas);
      canvas->sk_canvas()->clipRRect(
          SkRRect::MakeRectXY(gfx::RectToSkRect(card_), radius_, radius_),
          SkClipOp::kDifference, /*doAntiAlias=*/true);
      canvas->DrawRoundRect(gfx::RectF(shape), radius_, flags);
    }
    // Zen's 0.5px outline, just outside the card.
    cc::PaintFlags border;
    border.setAntiAlias(true);
    border.setStyle(cc::PaintFlags::kStroke_Style);
    border.setStrokeWidth(kFloatingUrlBarBorderWidth);
    border.setColor(colors->GetColor(kColorKoanFloatingUrlBarBorder));
    gfx::RectF ring(card_);
    ring.Outset(kFloatingUrlBarBorderWidth / 2);
    canvas->DrawRoundRect(ring, radius_ + kFloatingUrlBarBorderWidth / 2,
                          border);
  }

 private:
  void StopWatching() {
    if (browser_view_) {
      browser_view_->RemovePreTargetHandler(&press_watcher_);
      browser_view_observation_.Reset();
      browser_view_ = nullptr;
    }
  }

  // The window's presses, before the view they are for has them.
  class PressWatcher : public ui::EventHandler {
   public:
    explicit PressWatcher(KoanUrlBarBackdrop* backdrop) : backdrop_(backdrop) {}
    void OnMouseEvent(ui::MouseEvent* event) override {
      if (event->type() == ui::EventType::kMousePressed) {
        backdrop_->OnPressInWindow(event);
      }
    }

   private:
    const raw_ptr<KoanUrlBarBackdrop> backdrop_;
  };

  base::RepeatingClosure on_press_;
  base::RepeatingClosure on_press_elsewhere_;
  raw_ptr<BrowserView> browser_view_;
  PressWatcher press_watcher_{this};
  base::ScopedObservation<views::View, views::ViewObserver>
      browser_view_observation_{this};
  gfx::Rect card_;
  float radius_ = 0;
  bool frame_look_ = false;
  bool covered_ = false;
  // The suggestions frame's shadow around the card (SetCard()).
  raw_ptr<views::View> frame_border_ = nullptr;
};

BEGIN_METADATA(KoanUrlBarBackdrop)
END_METADATA

// The card's flat surface: behind the location bar (inside the toolbar), so
// the whole input row, including what the bar's rounded background leaves
// uncovered, is the card's colour.
class KoanUrlBarCardFill : public views::View {
  METADATA_HEADER(KoanUrlBarCardFill, views::View)

 public:
  KoanUrlBarCardFill() {
    SetProperty(views::kViewIgnoredByLayoutKey, true);
    SetCanProcessEventsWithinSubtree(false);
    GetViewAccessibility().SetIsIgnored(true);
  }

  // A glass card's fill is translucent (Zen's acrylic-urlbar fill over the
  // blurred page).
  void SetGlass(bool glass) {
    if (glass_ != glass) {
      glass_ = glass;
      SchedulePaint();
    }
  }
  // For UI DevTools (scripts/e2e/settings_effects_visual.mjs).
  bool GetGlass() const { return glass_; }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    canvas->FillRect(GetLocalBounds(),
                     GetColorProvider()->GetColor(
                         glass_ ? kColorKoanFloatingUrlBarGlass
                                : kColorKoanFloatingUrlBarBackground));
  }

 private:
  bool glass_ = false;
};

BEGIN_METADATA(KoanUrlBarCardFill)
ADD_READONLY_PROPERTY_METADATA(bool, Glass)
END_METADATA

// Over the floating card, in a layer of its own so that it is above the
// location bar's own layers (its icon's ink drop): the magnifier in place of
// the location icon, and the divider under the input that separates it from
// the suggestions.
class KoanUrlBarCardDecoration : public views::View {
  METADATA_HEADER(KoanUrlBarCardDecoration, views::View)

 public:
  KoanUrlBarCardDecoration() {
    // Paints over the toolbar but never takes an event.
    SetCanProcessEventsWithinSubtree(false);
    GetViewAccessibility().SetIsIgnored(true);
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
  }

  // `icon` is the location icon's bounds in this view. With `glyph_x`, the
  // magnifier's glyph starts there (Zen's inset), else it is centred on the
  // icon. `toolbar` is the toolbar's bounds in this view (the card fill is in
  // it): the card's colour goes everywhere else, the strip the toolbar, moved
  // right for Zen's text inset, leaves at the card's start, the input row's
  // top and bottom around it, and the suggestions under it. With `divider`
  // (suggestions under it; Zen's separator is the results view's top border)
  // a divider is at the bottom of the `input_row_height` tall input row.
  void SetLayout(const gfx::Rect& icon,
                 std::optional<int> glyph_x,
                 const gfx::Rect& toolbar,
                 int input_row_height,
                 bool divider) {
    if (icon_ != icon || glyph_x_ != glyph_x || toolbar_ != toolbar ||
        input_row_height_ != input_row_height || divider_ != divider) {
      icon_ = icon;
      glyph_x_ = glyph_x;
      toolbar_ = toolbar;
      input_row_height_ = input_row_height;
      divider_ = divider;
      SchedulePaint();
    }
  }

  // As KoanUrlBarCardFill::SetGlass(), for what SetLayout() says is outside
  // the toolbar.
  void SetGlass(bool glass) {
    if (glass_ != glass) {
      glass_ = glass;
      SchedulePaint();
    }
  }

  // It paints to a layer of its own, which a theme change (the Mode, or the
  // system's light/dark) doesn't repaint: it would keep the old colours
  // until something else repaints it (#564).
  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    SchedulePaint();
  }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    const ui::ColorProvider* colors = GetColorProvider();
    {
      // The card's fill there, as KoanUrlBarCardFill paints it in the toolbar
      // (not over it: a glass fill is translucent). Without it the top
      // container's own colour (the toolbar's, or nothing over a glass card's
      // blur) showed above the input row, as a second, darker card.
      gfx::ScopedCanvas scoped(canvas);
      canvas->sk_canvas()->clipRect(gfx::RectToSkRect(toolbar_),
                                    SkClipOp::kDifference);
      canvas->FillRect(
          GetLocalBounds(),
          colors->GetColor(glass_ ? kColorKoanFloatingUrlBarGlass
                                  : kColorKoanFloatingUrlBarBackground));
    }
    if (!icon_.IsEmpty()) {
      // A plain, muted magnifier: the location icon under it is hidden
      // (KoanUrlBarController::SetLocationIconHidden()), not painted over, so
      // nothing of its chip or its ink drop shows, glass or not.
      const gfx::ImageSkia magnifier = gfx::CreateVectorIcon(
          kKoanUrlbarSearchGlassIcon, kFloatingUrlBarMagnifierSize,
          colors->GetColor(ui::kColorIcon));
      const int x =
          glyph_x_
              ? *glyph_x_ -
                    static_cast<int>(std::lround(kFloatingUrlBarMagnifierSize *
                                                 kSearchGlassGlyphStart))
              : icon_.x() + (icon_.width() - magnifier.width()) / 2;
      canvas->DrawImageInt(
          magnifier, x, icon_.y() + (icon_.height() - magnifier.height()) / 2);
    }
    // A thin line inset from the card's edges (Zen's input row padding).
    if (divider_) {
      canvas->FillRect(
          gfx::Rect(kFloatingUrlBarDividerInset, input_row_height_ - 1,
                    std::max(0, width() - 2 * kFloatingUrlBarDividerInset), 1),
          colors->GetColor(kColorKoanFloatingUrlBarDivider));
    }
  }

 private:
  gfx::Rect icon_;
  std::optional<int> glyph_x_;
  gfx::Rect toolbar_;
  int input_row_height_ = 0;
  bool divider_ = false;
  bool glass_ = false;
};

BEGIN_METADATA(KoanUrlBarCardDecoration)
END_METADATA

KoanUrlBarController::KoanUrlBarController(
    BrowserView* browser_view,
    KoanCompactModeController* compact_mode)
    : browser_view_(browser_view), compact_mode_(compact_mode) {
  // Audit O15, the leak detector: Koan's card and its row styling are for
  // Chromium's Views suggestions popup; koan_feature_overrides.cc turns the
  // WebUI one off. Something turning it back on (a roll, the chrome://flags
  // entry) says so in the log, which the Mac harness and omnibox_lockdown
  // grep for: not a crash, a user can flip that flag.
  if (omnibox::IsWebUIOmniboxPopupEnabled()) {
    LOG(ERROR) << "Koan: Chromium's WebUI omnibox popup is on; the URL bar's "
                  "suggestions are not Zen's";
  }
  // The glass card follows its setting and Reduce Transparency live (the
  // window's activity is subscribed once it has a widget).
  if (g_browser_process && g_browser_process->local_state()) {
    prefs_registrar_.Init(g_browser_process->local_state());
    prefs_registrar_.Add(
        prefs::kLookAcrylicUrlBar,
        base::BindRepeating(&KoanUrlBarController::UpdateGlassCard,
                            base::Unretained(this)));
  }
  theme_observation_.Observe(ui::NativeTheme::GetInstanceForNativeUi());
}

KoanUrlBarController::~KoanUrlBarController() {
  if (views::View* omnibox = key_target_.view()) {
    omnibox->RemovePreTargetHandler(this);
  }
}

void KoanUrlBarController::UpdateKeyHandler() {
  // While the bar is open, or open for a new tab in the toolbar (the
  // multiple-toolbars layout), or over a Glance (wherever it edits: Esc
  // gives the Glance page focus back). Otherwise, without the Koan URL bar,
  // Chrome's Esc.
  LocationBarView* bar = location_bar();
  const bool handles_keys =
      (features::IsUrlBarEnabled() && (is_open() || new_tab_)) || glance_edit_;
  views::View* omnibox = handles_keys && bar ? bar->omnibox_view() : nullptr;
  if (key_target_.view() == omnibox) {
    return;
  }
  if (views::View* old_omnibox = key_target_.view()) {
    old_omnibox->RemovePreTargetHandler(this);
  }
  key_target_.SetView(omnibox);
  if (omnibox) {
    omnibox->AddPreTargetHandler(this);
  }
}

bool KoanUrlBarController::CanOpenBar() const {
  LocationBarView* bar = location_bar();
  // (In fullscreen, the toolbar is out of sight, except where Koan's hidden
  // toolbar opens it, or Koan's layout stays: on macOS, see
  // HidesFullscreenTopChrome().)
  return features::IsUrlBarEnabled() && browser_view_->GetIsNormalType() &&
         (!IsWindowFullscreen(browser_view_) ||
          compact_mode_->hides_toolbar() ||
          HidesFullscreenTopChrome(browser_view_)) &&
         !IsContentFullscreen(browser_view_) &&
         !browser_view_->browser()->GetTabStripModel()->empty() && bar &&
         bar->omnibox_view();
}

bool KoanUrlBarController::OpenForTabSearch() {
  if (!CanOpenBar()) {
    return false;
  }
  // The scope first: Zen's "search tabs" is the URL bar in its tabs search
  // mode: a "Tabs" chip and an empty input, with Enter on a match switching to
  // that tab. Chromium's is the @tabs keyword mode. Without it (the starter
  // pack is off, or the TemplateURLService isn't loaded yet) nothing is done
  // here, and the caller focuses the omnibox as Chromium's shortcut does.
  // The URL bar's own: a Space's real profile's when it shows one (#755).
  TemplateURLService* service =
      location_bar()->GetOmniboxController()->client()->GetTemplateURLService();
  const TemplateURL* tabs =
      service ? service->FindStarterPackTemplateURL(
                    template_url_starter_pack_data::StarterPackId::kTabs)
              : nullptr;
  if (!tabs || !tabs->CanBeUsedForKeywordMatching()) {
    return false;
  }
  // A new-tab bar that is open is not this one (its Enter would open a tab).
  if (new_tab_) {
    EndNewTabSession(/*committed=*/false);
  }
  LocationBarView* bar = location_bar();
  bar->FocusLocation(/*is_user_initiated=*/true,
                     /*clear_focus_if_failed=*/false);
  if (!bar->omnibox_view()->HasFocus()) {
    return false;
  }
  // Already focused before (no focus change): place it.
  if (is_open()) {
    SetPlacement(DesiredPlacement());
  }
  // The keyword mode has to be entered explicitly: SetUserText() clears it, and
  // only typing the space after the keyword turns it on, so setting "@tabs "
  // as text would be a plain web search.
  OmniboxView* view = bar->omnibox_view();
  view->SetUserText(std::u16string(), /*update_popup=*/false);
  bar->GetOmniboxController()->edit_model()->EnterKeywordMode(
      metrics::OmniboxEventProto::KEYBOARD_SHORTCUT, tabs,
      AutocompleteMatch::GetKeywordPlaceholder(
          tabs, /*is_history_embeddings_enabled=*/false));
  return true;
}

bool KoanUrlBarController::OpenForNewTab() {
  if (!CanOpenBar() || !browser_view_->GetProfile()
                            ->GetOriginalProfile()
                            ->GetPrefs()
                            ->GetBoolean(prefs::kUrlBarReplaceNewTab)) {
    return false;
  }
  // Zen: the shortcut again closes the bar it opened.
  if (new_tab_) {
    Close();
    return true;
  }
  return StartNewTabSession();
}

bool KoanUrlBarController::OpenForQuickWindow() {
  if (!CanOpenBar()) {
    return false;
  }
  if (new_tab_) {
    // Again: closes it. A bar open for a new tab becomes one for a quick
    // window.
    if (quick_window_) {
      Close();
    } else {
      quick_window_ = true;
    }
    return true;
  }
  quick_window_ = true;
  if (!StartNewTabSession()) {
    quick_window_ = false;
    return false;
  }
  return true;
}

bool KoanUrlBarController::TakeQuickWindowPick() {
  if (!quick_window_) {
    return false;
  }
  quick_window_ = false;
  EndNewTabSession(/*committed=*/true);
  return true;
}

bool KoanUrlBarController::StartNewTabSession() {
  LocationBarView* bar = location_bar();
  new_tab_ = true;
  // The keyboard: floating, even if the pill was being edited.
  edit_in_pill_ = false;
  UpdateKeyHandler();
  SetNewTabRowSelected(true);
  std::u16string text;
  if (base::TimeTicks::Now() - last_search_time_ < kKeepLastSearch) {
    text = last_search_;
  }
  last_search_.clear();
  // Not "user initiated": that would start the zero-prefix request with the
  // page's address, and the empty box needs its own, below.
  bar->FocusLocation(/*is_user_initiated=*/false,
                     /*clear_focus_if_failed=*/false);
  if (!bar->omnibox_view()->HasFocus()) {
    DLOG(WARNING) << "Koan: Cmd+T could not focus the URL bar; opening a tab";
    new_tab_ = false;
    UpdateKeyHandler();
    SetNewTabRowSelected(false);
    return false;
  }
  // Already focused before (no focus change): place it for the new tab.
  if (is_open()) {
    SetPlacement(DesiredPlacement());
  }
  // Zen opens the new-tab bar empty (or with the unfinished search). Empty,
  // it lists the open tabs and the most visited sites at once
  // (koan_zero_suggest.h).
  if (text.empty()) {
    bar->omnibox_view()->SetUserText(text, /*update_popup=*/false);
    OmniboxController* omnibox_controller = bar->GetOmniboxController();
    omnibox_controller->StopAutocomplete(/*clear_result=*/true);
    omnibox_controller->edit_model()->StartZeroSuggestRequest(
        /*user_clobbered_permanent_text=*/true);
    // Upstream drops that request while the page has no entry yet (a window's
    // first tab, still starting) or the popup is still closing: ask again
    // until the list is up.
    text_was_empty_ = true;
    ScheduleEmptyListRetry(kZeroSuggestRetries);
  } else {
    text_was_empty_ = false;
    bar->omnibox_view()->SetUserText(text, /*update_popup=*/true);
  }
  return true;
}

void KoanUrlBarController::ScheduleEmptyListRetry(int retries_left) {
  // One chain at a time, however often the text goes empty meanwhile.
  if (retries_left == kZeroSuggestRetries) {
    if (empty_list_retry_running_) {
      return;
    }
    empty_list_retry_running_ = true;
  }
  // The first attempt in the next task (the list is back at once when the
  // previous request is done); the retries after a pause.
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(&KoanUrlBarController::RetryEmptyList,
                     weak_factory_.GetWeakPtr(), retries_left),
      retries_left == kZeroSuggestRetries ? base::TimeDelta()
                                          : kZeroSuggestRetryDelay);
}

void KoanUrlBarController::RetryEmptyList(int retries_left) {
  LocationBarView* bar = location_bar();
  if ((!new_tab_ && !is_open()) || !bar || !bar->omnibox_view() ||
      !bar->omnibox_view()->HasFocus() ||
      !bar->omnibox_view()->GetText().empty()) {
    empty_list_retry_running_ = false;
    return;
  }
  OmniboxController* omnibox_controller = bar->GetOmniboxController();
  if (omnibox_controller->IsPopupOpen() ||
      omnibox_controller->edit_model()->is_keyword_selected()) {
    empty_list_retry_running_ = false;
    return;
  }
  // Not while a request is running (the top sites are on their way): that
  // would drop its answer. Ask again once it is done.
  if (omnibox_controller->autocomplete_controller()->done()) {
    omnibox_controller->edit_model()->StartZeroSuggestRequest(
        /*user_clobbered_permanent_text=*/true);
  }
  if (retries_left > 1) {
    ScheduleEmptyListRetry(retries_left - 1);
  } else {
    empty_list_retry_running_ = false;
  }
}

bool KoanUrlBarController::OpenForEmptySplit(
    base::OnceCallback<void(bool picked)> on_closed) {
  // Not Cmd+T's toggle: a new-tab bar open now ends first.
  EndNewTabSession(/*committed=*/false);
  if (!OpenForNewTab()) {
    return false;
  }
  new_tab_closed_ = std::move(on_closed);
  return true;
}

bool KoanUrlBarController::OpenForGlance(const GURL& url) {
  LocationBarView* bar = location_bar();
  if (!browser_view_->GetIsNormalType() || IsContentFullscreen(browser_view_) ||
      !bar || !bar->omnibox_view()) {
    return false;
  }
  EndNewTabSession(/*committed=*/false);
#if BUILDFLAG(IS_MAC)
  // The card's window is key; the omnibox is in the browser window. Before
  // the edit starts: making the browser window key restores its focus (the
  // tab's page), and that focus change ends a Glance edit (OnFocusChanged()).
  // The bar then floated, Enter loaded the address in the tab, and Esc gave
  // the focus to the tab under the card, so Esc no longer closed it (#629).
  browser_view_->GetWidget()->Activate();
#endif
  glance_edit_ = true;
  UpdateKeyHandler();
  bar->FocusLocation(/*is_user_initiated=*/true,
                     /*clear_focus_if_failed=*/false);
  if (!bar->omnibox_view()->HasFocus()) {
    glance_edit_ = false;
    UpdateKeyHandler();
    return false;
  }
  // Already focused before (no focus change): place it for the Glance.
  if (is_open()) {
    SetPlacement(DesiredPlacement());
  }
  // The Glance page's address, not the tab's (which the omnibox shows), to
  // edit; Zen selects it all.
  bar->omnibox_view()->SetUserText(base::UTF8ToUTF16(url.spec()),
                                   /*update_popup=*/false);
  bar->omnibox_view()->SelectAll(/*reversed=*/true);
  return true;
}

bool KoanUrlBarController::TakeGlanceEdit() {
  if (!glance_edit_) {
    return false;
  }
  glance_edit_ = false;
  UpdateKeyHandler();
  return true;
}

void KoanUrlBarController::OnAddedToWidget() {
  // On Wayland the window is shown, and activated, only later: until then the
  // bar can't take the focus and doesn't open (StartNewTabSession()), and the
  // focus that comes with the activation then floats the omnibox for the
  // page, showing "about:blank" over a start on about:blank (#779). So try
  // again on the first activation.
  if (views::Widget* widget = browser_view_->GetWidget();
      widget && !widget->IsActive() &&
      !first_activation_observation_.IsObserving()) {
    first_activation_observation_.Observe(widget);
  }
  // After the window has been laid out and shown (and the welcome has had its
  // say).
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<KoanUrlBarController> self) {
                       // Tried again only if the bar is wanted but couldn't
                       // open.
                       if (self && self->OpenOnStartup(/*retry=*/false) !=
                                       StartupOpen::kCouldNotOpen) {
                         self->first_activation_observation_.Reset();
                       }
                     },
                     weak_factory_.GetWeakPtr()));
}

void KoanUrlBarController::OnWidgetActivationChanged(views::Widget* widget,
                                                     bool active) {
  if (!active) {
    return;
  }
  first_activation_observation_.Reset();
  // Once the activation's own focus changes are done.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<KoanUrlBarController> self) {
                       if (self) {
                         self->OpenOnStartup(/*retry=*/true);
                       }
                     },
                     weak_factory_.GetWeakPtr()));
}

void KoanUrlBarController::OnWidgetDestroying(views::Widget* widget) {
  first_activation_observation_.Reset();
}

KoanUrlBarController::StartupOpen KoanUrlBarController::OpenOnStartup(
    bool retry) {
  Profile* profile = browser_view_->GetProfile();
  BrowserWindowInterface* browser = browser_view_->browser();
  const KoanWelcome* welcome =
      KoanBrowserViewController::From(browser_view_)->welcome();
  if (!features::IsUrlBarEnabled() || profile->IsOffTheRecord() ||
      browser->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      !profile->GetPrefs()->GetBoolean(prefs::kUrlBarReplaceNewTab) ||
      (welcome && welcome->is_pending()) ||
      SessionRestore::IsRestoring(profile) || !browser_view_->GetWidget()) {
    return StartupOpen::kNotWanted;
  }
  // Only a window that starts on a new tab page: its only tab, on the empty
  // page. (No tab yet: it comes later in this start.)
  const TabStripModel* model = browser->GetTabStripModel();
  if (model->empty()) {
    return StartupOpen::kCouldNotOpen;
  }
  if (model->count() != 1) {
    return StartupOpen::kNotWanted;
  }
  content::WebContents* contents = model->GetWebContentsAt(0);
  // The window's own first tab, not one adopted from another window (a tab
  // dragged out, "Move to new window", chrome.windows.create({tabId})): that
  // one has committed pages already, where a tab made with the window is
  // still on its initial navigation. Zen opens the bar only on its own empty
  // tab. This relies on the first try running before the first navigation
  // commits; if that order ever changes the bar just does not open on
  // startup. The first activation's try (on Wayland) can come after the
  // launch page (about:blank) committed: then the tab is still the window's
  // own if that is its only page. (Not during a tab drag either.)
  if (TabDragController::IsActive() ||
      !(contents->GetController().IsInitialBlankNavigation() ||
        (retry && contents->GetController().GetEntryCount() == 1))) {
    return StartupOpen::kNotWanted;
  }
  const GURL& url = contents->GetVisibleURL();
  const bool empty_page =
      url.IsAboutBlank() || (url.SchemeIs(content::kChromeUIScheme) &&
                             (url.host() == chrome::kChromeUINewTabHost ||
                              url.host() == kNewTabHost));
  if (!empty_page || new_tab_ || (!retry && is_open())) {
    return StartupOpen::kNotWanted;
  }
  // An omnibox the activation's focus floated becomes the New Tab bar.
  return OpenForNewTab() ? StartupOpen::kOpened : StartupOpen::kCouldNotOpen;
}

void KoanUrlBarController::Close() {
  LocationBarView* bar = location_bar();
  KoanBrowserViewController* controller =
      KoanBrowserViewController::From(browser_view_);
  // Over a Glance its page gets the focus back, however the bar was opened:
  // the tab's page is under the card (Zen: the Glance is the selected tab).
  if (controller && controller->glance()->is_open() &&
      !controller->glance()->is_closing()) {
    controller->glance()->FocusPage();
  } else if (views::WebView* web_view =
                 browser_view_->GetActiveContentsWebView()) {
    web_view->RequestFocus();
  }
  views::FocusManager* focus_manager = browser_view_->GetFocusManager();
  if (bar && focus_manager && focus_manager->GetFocusedView() &&
      bar->Contains(focus_manager->GetFocusedView())) {
    focus_manager->ClearFocus();
  }
}

void KoanUrlBarController::CloseIfStillEditing() {
  LocationBarView* bar = location_bar();
  views::FocusManager* focus_manager = browser_view_->GetFocusManager();
  views::Widget* widget = browser_view_->GetWidget();
  // Not when the press opened a bubble (the site panel): Close() focuses the
  // page, which would take the window's activation back and close it. The
  // bar then stays, as when the window loses the focus.
  if (is_open() && bar && widget && widget->IsActive() && focus_manager &&
      focus_manager->GetFocusedView() &&
      bar->Contains(focus_manager->GetFocusedView())) {
    Close();
  }
}

void KoanUrlBarController::OnBrowserViewLayout() {
  if (!is_open()) {
    return;
  }
  if (DesiredPlacement() != placement_) {
    // Placements change views; not during layout.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&KoanUrlBarController::OnModeChanged,
                                  weak_factory_.GetWeakPtr()));
    return;
  }
  Layout();
}

void KoanUrlBarController::OnModeChanged() {
  views::FocusManager* focus_manager = browser_view_->GetFocusManager();
  LocationBarView* bar = location_bar();
  const bool editing = bar && focus_manager &&
                       focus_manager->GetFocusedView() &&
                       bar->Contains(focus_manager->GetFocusedView());
  SetPlacement(editing ? DesiredPlacement() : Placement::kNone);
}

void KoanUrlBarController::OnFocusChanged(views::View* focused_now) {
  // A tab-modal dialog over the hidden bar has the focus (Z43): the bar comes
  // back when it closes.
  if (yielded_to_dialog_ && IsTabModalDialogActive()) {
    return;
  }
  SetYieldedToDialog(false);
  // The focus leaves with the window (Alt-Tab, another window) and comes
  // back with it: keep the bar, what was typed and the new-tab session, like
  // Zen. Views clears the focus after the widget is inactive.
  views::Widget* widget = browser_view_->GetWidget();
  if (!focused_now && widget && !widget->IsActive()) {
    left_with_window_ = is_open();
    return;
  }
  LocationBarView* bar = location_bar();
  const bool came_back = std::exchange(left_with_window_, false);
  if (focused_now && bar && bar->Contains(focused_now)) {
    if (!is_open()) {
      user_input_in_progress_ =
          bar->GetOmniboxController()->edit_model()->user_input_in_progress();
    }
    // Z23: upstream closed the suggestions when the window lost the focus
    // (OmniboxViewViews::OnBlur, PopupCloseReason::kBlur); Zen's are still
    // there when it comes back. What was typed is kept, so ask again, once
    // the omnibox has taken the focus itself.
    if (came_back && is_open()) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&KoanUrlBarController::ReopenSuggestions,
                                    weak_factory_.GetWeakPtr(),
                                    /*came_back=*/true));
    }
    SetPlacement(DesiredPlacement());
    // An invisible focus (search::FocusOmnibox(OMNIBOX_FOCUS_INVISIBLE), from
    // a search page's own box) is not the user asking for the URL bar. Upstream
    // focuses the omnibox first and marks the focus invisible afterwards, so
    // this can only be told once it has finished: look again then.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&KoanUrlBarController::CloseIfFocusInvisible,
                                  weak_factory_.GetWeakPtr()));
    return;
  }
  const bool was_open = is_open() || new_tab_;
  EndNewTabSession(/*committed=*/false);
  glance_edit_ = false;
  EndEditing();
  // Like Zen's single toolbar, a closed bar shows the page's address again
  // (the pill shows it; the omnibox is out of sight).
  if (was_open && bar && features::IsUrlBarEnabled()) {
    bar->Revert();
  }
}

void KoanUrlBarController::ReopenSuggestions(bool came_back) {
  LocationBarView* bar = location_bar();
  if (!is_open() || !bar || !bar->omnibox_view() ||
      !bar->omnibox_view()->HasFocus()) {
    return;
  }
  OmniboxController* omnibox = bar->GetOmniboxController();
  if (omnibox->IsPopupOpen()) {
    return;
  }
  if (bar->omnibox_view()->GetText().empty() &&
      !omnibox->edit_model()->is_keyword_selected()) {
    ScheduleEmptyListRetry(kZeroSuggestRetries);
  } else if (omnibox->edit_model()->user_input_in_progress()) {
    omnibox->edit_model()->StartAutocomplete(
        /*prevent_inline_autocomplete=*/true);
  } else if (came_back && !omnibox->edit_model()->is_keyword_selected()) {
    // Cmd+L (or a click on the pill) shows the page's whole address, selected,
    // without starting a user edit. Upstream's OnBlur put the elided address
    // back as the window left (its popup was open) and dropped the selection;
    // Zen keeps both. Focus it as Cmd+L does: the whole address, selected,
    // with its on-focus suggestions.
    bar->omnibox_view()->SetFocus(/*is_user_initiated=*/true);
  } else {
    // Cmd+L selects the page's address without starting a user edit. A
    // regular autocomplete would not restore its on-focus popup; leaving
    // that popup closed also exposes Chromium's rounded input and focus
    // ring instead of the card the user opened.
    omnibox->edit_model()->StartZeroSuggestRequest(
        /*user_clobbered_permanent_text=*/false);
  }
}

bool KoanUrlBarController::IsTabModalDialogActive() const {
  return dialog_observation_.IsObserving() &&
         dialog_observation_.GetSource()->IsDialogActive();
}

void KoanUrlBarController::OnWillShow() {
  if (is_open()) {
    SetYieldedToDialog(true);
  }
}

void KoanUrlBarController::SetYieldedToDialog(bool yielded) {
  if (yielded_to_dialog_ == yielded) {
    return;
  }
  yielded_to_dialog_ = yielded;
  views::View* top_container = browser_view_->top_container();
  if (ui::Layer* layer = top_container->layer()) {
    layer->SetOpacity(yielded ? 0.0f : 1.0f);
  }
  top_container->SetCanProcessEventsWithinSubtree(!yielded);
  if (yielded) {
    dialog_gone_timer_.Start(FROM_HERE, base::Milliseconds(100), this,
                             &KoanUrlBarController::CheckDialogGone);
  } else {
    dialog_gone_timer_.Stop();
  }
}

void KoanUrlBarController::CheckDialogGone() {
  if (!IsTabModalDialogActive()) {
    SetYieldedToDialog(false);
  }
}

void KoanUrlBarController::CloseIfFocusInvisible() {
  LocationBarView* bar = location_bar();
  if (!is_open() || new_tab_ || !bar || !bar->omnibox_view() ||
      !bar->omnibox_view()->HasFocus() ||
      bar->GetOmniboxController()->edit_model()->focus_state() !=
          OMNIBOX_FOCUS_INVISIBLE) {
    return;
  }
  // Not just EndEditing(): the omnibox would keep its hidden focus, and a
  // click on the pill, Cmd+L (no focus change) and typing would do nothing
  // visible. The page gets the focus; a page that wants the omnibox for its
  // own box (a fakebox) asks again.
  Close();
}

void KoanUrlBarController::OnFocusLocationCommand() {
  // Cmd+L floats the bar, also when it is already open in the pill (no focus
  // change then, so nothing else would move it).
  edit_in_pill_ = false;
  if (is_open()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&KoanUrlBarController::FloatIfOpenInPill,
                                  weak_factory_.GetWeakPtr()));
  }
}

void KoanUrlBarController::FloatIfOpenInPill() {
  if (placement_ == Placement::kInPill) {
    SetPlacement(DesiredPlacement());
  }
}

void KoanUrlBarController::NoteEditInPill() {
  edit_in_pill_ = true;
}

void KoanUrlBarController::FocusLocationInPill() {
  LocationBarView* bar = location_bar();
  if (!bar) {
    return;
  }
  edit_in_pill_ = true;
  bar->FocusLocation(/*is_user_initiated=*/true,
                     /*clear_focus_if_failed=*/false);
  // A focus that failed (content fullscreen, no omnibox) must not leave the
  // next keyboard-only focus (Ctrl+K, F6) editing in the pill.
  if (!bar->omnibox_view() || !bar->omnibox_view()->HasFocus()) {
    edit_in_pill_ = false;
    return;
  }
  // Zen (Firefox's browser.urlbar.clickSelectsAll): a click on the pill
  // selects the whole address, so typing replaces it. SetFocus() selects all
  // already, but the rest of the click (its release, the in-pill layout, a
  // window activation on macOS) can move the caret, so select again once
  // it's done, unless typing has started.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&KoanUrlBarController::SelectAllIfUntouched,
                                weak_factory_.GetWeakPtr()));
}

void KoanUrlBarController::SelectAllIfUntouched() {
  LocationBarView* bar = location_bar();
  if (!bar || !bar->omnibox_view() || !bar->omnibox_view()->HasFocus() ||
      bar->GetOmniboxController()->edit_model()->user_input_in_progress()) {
    return;
  }
  bar->omnibox_view()->SelectAll(/*reversed=*/true);
}

void KoanUrlBarController::EndEditing() {
  edit_in_pill_ = false;
  text_was_empty_ = false;
  SetPlacement(Placement::kNone);
  floated_ = false;
  user_input_in_progress_ = false;
}

void KoanUrlBarController::OnOmniboxChanged(bool user_input_in_progress) {
  // The text was deleted back to nothing: Zen lists the open tabs and top
  // sites again. Chromium asks for zero-prefix suggestions only when the user
  // *starts* editing with an empty box (OmniboxEditModel::UpdateInput()); text
  // deleted to empty is an ordinary empty input with no suggestions, which
  // the zero-prefix provider (koan_zero_suggest.h) does not answer. Only on
  // the change from text to none: asking again makes this run again (the
  // first pass of a request always reports a change), so every later empty
  // call would ask once more, for ever when there is nothing to list.
  if ((is_open() || new_tab_) && features::IsUrlBarEnabled() &&
      location_bar() && location_bar()->omnibox_view()) {
    const bool empty = location_bar()->omnibox_view()->GetText().empty() &&
                       !location_bar()
                            ->GetOmniboxController()
                            ->edit_model()
                            ->is_keyword_selected();
    if (empty && !text_was_empty_) {
      ScheduleEmptyListRetry(kZeroSuggestRetries);
    }
    text_was_empty_ = empty;
  }
  if ((!is_open() && !new_tab_) ||
      user_input_in_progress == user_input_in_progress_) {
    return;
  }
  user_input_in_progress_ = user_input_in_progress;
  // Called from LocationBarView::OnChanged(): move the bar afterwards.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&KoanUrlBarController::UpdatePlacementOnInput,
                                weak_factory_.GetWeakPtr()));
}

void KoanUrlBarController::UpdatePlacementOnInput() {
  if (!is_open()) {
    return;
  }
  SetPlacement(DesiredPlacement());
  // "normal" widens over the page while typing.
  Layout();
}

bool KoanUrlBarController::TakeNewTabDisposition() {
  if (!new_tab_) {
    return false;
  }
  EndNewTabSession(/*committed=*/true);
  return true;
}

void KoanUrlBarController::SetNewTabRowSelected(bool selected) {
  if (KoanBrowserViewController* controller =
          KoanBrowserViewController::From(browser_view_);
      controller && controller->sidebar_tabs()) {
    controller->sidebar_tabs()->SetNewTabSelected(selected);
  }
}

void KoanUrlBarController::EndNewTabSession(bool committed) {
  if (!committed) {
    quick_window_ = false;
  }
  if (!new_tab_) {
    return;
  }
  new_tab_ = false;
  text_was_empty_ = false;
  UpdateKeyHandler();
  SetNewTabRowSelected(false);
  if (new_tab_closed_) {
    // A pick ends the session before its tab opens; the callback looks at
    // the tab strip after that, and never from inside its notifications.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(std::move(new_tab_closed_), committed));
  }
  LocationBarView* bar = location_bar();
  if (!committed && user_input_in_progress_ && bar && bar->omnibox_view()) {
    last_search_ = bar->omnibox_view()->GetText();
    last_search_time_ = base::TimeTicks::Now();
  }
}

std::string KoanUrlBarController::Behavior() const {
  return browser_view_->GetProfile()
      ->GetOriginalProfile()
      ->GetPrefs()
      ->GetString(prefs::kUrlBarBehavior);
}

LocationBarView* KoanUrlBarController::location_bar() const {
  return browser_view_->GetLocationBarView();
}

bool KoanUrlBarController::IsPillAvailable() const {
  KoanSidebarNavView* nav = compact_mode_->sidebar_nav();
  return nav && nav->url_pill()->IsDrawn() &&
         !nav->url_pill()->GetVisibleBounds().IsEmpty();
}

KoanUrlBarController::Placement KoanUrlBarController::DesiredPlacement() const {
  // In the multiple-toolbars layout the omnibox edits in the toolbar (also
  // in macOS' fullscreen, where the toolbar stays, see
  // HidesFullscreenTopChrome()).
  if (!compact_mode_->hides_toolbar() || IsContentFullscreen(browser_view_)) {
    return Placement::kNone;
  }
  // Without the Koan URL bar, Koan's earlier behaviour: always floating.
  if (!features::IsUrlBarEnabled()) {
    return Placement::kFloating;
  }
  // Over a Glance (⌘L edits the Glance page's address) it stays in the pill:
  // floating, it would be under the Glance card, a child window above the
  // window's contents. *(live check: compact mode with the sidebar hidden,
  // where it floats)*
  if (glance_edit_ && !compact_mode_->hides_sidebar() && IsPillAvailable()) {
    return Placement::kInPill;
  }
  // Compact mode with the sidebar hidden floats it too when it's opened from
  // a peeked sidebar's pill: Chromium collapses an expanded-on-hover sidebar
  // while the omnibox's suggestions are open, which would take the pill away.
  const std::string behavior = Behavior();
  if (floated_ || behavior == prefs::kUrlBarBehaviorFloat ||
      compact_mode_->hides_sidebar() || !IsPillAvailable()) {
    return Placement::kFloating;
  }
  // Zen's floating-on-type: the bar floats unless the input was focused by a
  // mouse press (UrlbarInputBase #openPopover, test_Click_Shoudnt_FLoat_
  // Urlbar): Cmd+L and Cmd+T float at once, and a click on the pill edits in
  // the pill, which grows over the page as you type. Zen decides this once,
  // when the bar opens (#openPopover returns early once it is open): typing
  // after a click never floats it.
  if (behavior != prefs::kUrlBarBehaviorNormal &&
      (!edit_in_pill_ || new_tab_)) {
    return Placement::kFloating;
  }
  return Placement::kInPill;
}

void KoanUrlBarController::SetPlacement(Placement placement) {
  if (placement == placement_) {
    return;
  }
  views::View* top_container = browser_view_->top_container();
  LocationBarView* bar = location_bar();
  const bool opening = placement_ == Placement::kNone;
  if (placement == Placement::kNone || !bar || !bar->parent() ||
      !top_container->layer() || !top_container->parent() ||
      !browser_view_->toolbar()) {
    if (opening) {
      return;
    }
    // Closing: put everything back.
    SetYieldedToDialog(false);
    dialog_observation_.Reset();
    dialog_watch_.reset();
    left_with_window_ = false;
    if (KoanSidebarNavView* nav = compact_mode_->sidebar_nav()) {
      nav->SetEditing(false);
    }
    top_container_observation_.Reset();
    toolbar_observation_.Reset();
    sibling_observation_.RemoveAllObservations();
    {
      base::AutoReset<bool> changing(&changing_toolbar_visibility_, true);
      for (const auto& [view, visible] : restore_) {
        view->SetVisible(visible);
      }
    }
    restore_.clear();
    card_size_ = gfx::Size();
    input_row_height_ = 0;
    popup_results_height_ = 0;
    if (ui::Layer* layer = top_container->layer()) {
      layer->GetAnimator()->AbortAllAnimations();
      layer->SetOpacity(1.0f);
      layer->SetRoundedCornerRadius(gfx::RoundedCornersF());
      layer->SetMasksToBounds(false);
    }
    placement_ = Placement::kNone;
    UpdateKeyHandler();
    ApplyCardStyle();
    RefreshPageActions();
    browser_view_->InvalidateLayout();
    compact_mode_->OnUrlBarOpenChanged();
    return;
  }

  placement_ = placement;
  if (placement == Placement::kFloating) {
    floated_ = true;
  }
  if (opening) {
    // Audit O15, also on every opening: the AI Mode popup (the composebox
    // that covers the location bar) must not be reachable in a Koan window.
    if (omnibox::IsAimPopupEnabled(browser_view_->GetProfile())) {
      LOG(ERROR) << "Koan: Chromium's AI Mode omnibox popup is available";
    }
    if (KoanSidebarNavView* nav = compact_mode_->sidebar_nav()) {
      nav->SetEditing(true);
    }
    // Z43: a tab-modal dialog of the page hides the bar while it shows.
    content::WebContents* contents = browser_view_->GetActiveWebContents();
    if (auto* dialogs =
            contents
                ? web_modal::WebContentsModalDialogManager::FromWebContents(
                      contents)
                : nullptr) {
      dialog_observation_.Observe(dialogs);
      dialog_watch_ = std::make_unique<DialogContentsWatch>(
          contents, base::BindOnce(
                        [](KoanUrlBarController* self) {
                          self->dialog_observation_.Reset();
                          // (Destroys the watch; it returns right after.)
                          self->dialog_watch_.reset();
                        },
                        base::Unretained(this)));
    }
    // Just the location bar: hide the rest of the toolbar, remembering what
    // to restore (and watching for other code showing things meanwhile).
    for (views::View* sibling : bar->parent()->children()) {
      if (sibling != bar) {
        restore_[sibling] = sibling->GetVisible();
        sibling_observation_.AddObservation(sibling);
      }
    }
    HideToolbarSiblings();
    top_container->SetCanProcessEventsWithinSubtree(true);
    top_container_observation_.Observe(top_container);
    toolbar_observation_.Observe(browser_view_->toolbar());
    if (!popup_state_subscription_) {
      // Upstream's own signal that the popup opened or closed: the card
      // follows it (OnPopupStateChanged()).
      popup_state_subscription_ =
          bar->GetOmniboxController()
              ->popup_state_manager()
              ->AddPopupStateChangedCallback(base::BindRepeating(
                  &KoanUrlBarController::OnPopupStateChanged,
                  base::Unretained(this)));
    }
    UpdateKeyHandler();
    ui::Layer* layer = top_container->layer();
    layer->GetAnimator()->AbortAllAnimations();
    layer->SetTransform(gfx::Transform());
    RefreshPageActions();
    compact_mode_->OnUrlBarOpenChanged();
  }
  // The style first: the larger floating font can change the toolbar's
  // preferred height.
  ApplyCardStyle();
  Layout();
  // Zen 1.24b on macOS opens and closes the bar in a single frame: no fade.
  if (IsFloatingZenCard() && !popup_in_card_ &&
      bar->GetOmniboxController()->IsPopupOpen()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&KoanUrlBarController::RebuildPopupForCard,
                                  weak_factory_.GetWeakPtr()));
  }
}

void KoanUrlBarController::RebuildPopupForCard() {
  LocationBarView* bar = location_bar();
  if (!IsFloatingZenCard() || popup_in_card_ || !bar || !bar->omnibox_view() ||
      !bar->omnibox_view()->HasFocus()) {
    return;
  }
  OmniboxController* omnibox = bar->GetOmniboxController();
  if (!omnibox->IsPopupOpen()) {
    return;
  }
  // Clearing the result closes the popup (its frame goes with it); the next
  // one, asked for once that is done, is built for the card.
  omnibox->StopAutocomplete(/*clear_result=*/true);
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&KoanUrlBarController::ReopenSuggestions,
                                weak_factory_.GetWeakPtr(),
                                /*came_back=*/false));
}

bool KoanUrlBarController::OnOmniboxPopupFrameCreated() {
  LocationBarView* bar = location_bar();
  popup_in_card_ = is_open() && IsFloatingZenCard() && bar;
  popup_results_height_ = 0;
  return popup_in_card_;
}

void KoanUrlBarController::OnPopupStateChanged(OmniboxPopupState old_state,
                                               OmniboxPopupState new_state) {
  if (new_state != OmniboxPopupState::kClassic) {
    popup_in_card_ = false;
    popup_results_height_ = 0;
  }
  // Zen's card shrinks back to its input row when the popup closes; shadcn's
  // takes back the shadow that the suggestions frame over it had.
  Layout();
}

void KoanUrlBarController::AdjustOmniboxPopupBounds(int results_height,
                                                    gfx::Rect& bounds) {
  if (!popup_in_card_ || !is_open() || !IsFloatingZenCard() ||
      input_row_height_ <= 0) {
    return;
  }
  results_height = std::max(0, results_height);
  if (popup_results_height_ != results_height) {
    popup_results_height_ = results_height;
    Layout();
  }
  // The card's part under its input row, to the pixel: the popup paints no
  // surface of its own there (PaintsOmniboxPopupSurface()).
  const gfx::Rect card = browser_view_->top_container()->GetBoundsInScreen();
  bounds = gfx::Rect(card.x(), card.y() + input_row_height_, card.width(),
                     results_height);
}

void KoanUrlBarController::RefreshPageActions() {
  // The location bar asks HidesPageActionIcons() when it changes. Not while
  // it is out of a window (OnChanged() needs its colour provider).
  LocationBarView* bar = location_bar();
  if (bar && bar->GetWidget()) {
    LocationBar* location = bar;
    location->OnChanged();
    location->UpdateContentSettingsIcons();
  }
}

void KoanUrlBarController::HideToolbarSiblings() {
  if (!is_open()) {
    return;
  }
  base::AutoReset<bool> changing(&changing_toolbar_visibility_, true);
  for (const auto& [view, visible] : restore_) {
    view->SetVisible(false);
  }
}

void KoanUrlBarController::ApplyCardStyle() {
  const bool floating = placement_ == Placement::kFloating;
  // Zen's look (larger font, the shadow and click-outside backdrop) comes
  // with the Koan URL bar; without it, the plain card.
  const bool zen_card = floating && features::IsUrlBarEnabled();
  LocationBarView* bar = location_bar();
  OmniboxViewViews* omnibox = bar ? bar->omnibox_view() : nullptr;

  // Zen's floating bar has a larger font than the toolbar's.
  if (zen_card && !omnibox_font_ && omnibox) {
    omnibox_font_ = omnibox->GetFontList();
    // Zen: 1.5em of 11pt, weight 500.
    omnibox->SetFontList(
        omnibox_font_
            ->DeriveWithSizeDelta(
                FloatingUrlBarFontSize(omnibox_font_->GetFontSize()) -
                omnibox_font_->GetFontSize())
            .DeriveWithWeight(look::IsShadcnStyle()
                                  ? gfx::Font::Weight::NORMAL
                                  : gfx::Font::Weight::MEDIUM));
  } else if (!zen_card && omnibox_font_) {
    if (omnibox) {
      omnibox->SetFontList(*omnibox_font_);
    }
    omnibox_font_.reset();
  }

  views::View* top_container = browser_view_->top_container();
  if (zen_card && !backdrop_ && top_container->parent()) {
    views::View* overlay = top_container->parent();
    backdrop_ = overlay->AddChildViewAt(
        std::make_unique<KoanUrlBarBackdrop>(
            base::BindRepeating(&KoanUrlBarController::Close,
                                weak_factory_.GetWeakPtr()),
            base::BindRepeating(&KoanUrlBarController::CloseIfStillEditing,
                                weak_factory_.GetWeakPtr()),
            browser_view_),
        overlay->GetIndexOf(top_container).value());
    backdrop_->SetPaintToLayer();
    backdrop_->layer()->SetFillsBoundsOpaquely(false);
  } else if (!zen_card && backdrop_) {
    views::View* overlay = backdrop_->parent();
    overlay->RemoveChildViewT(std::exchange(backdrop_, nullptr));
  }

  ToolbarView* toolbar = browser_view_->toolbar();
  if (IsCommandCard() && !decoration_) {
    // The fill goes first in the toolbar, so it is under the location bar.
    fill_ = toolbar->AddChildViewAt(std::make_unique<KoanUrlBarCardFill>(), 0);
    decoration_ = top_container->AddChildView(
        std::make_unique<KoanUrlBarCardDecoration>());
    SetLocationIconHidden(true);
  } else if (!IsCommandCard() && decoration_) {
    SetLocationIconHidden(false);
    top_container->RemoveChildViewT(std::exchange(decoration_, nullptr));
    toolbar->RemoveChildViewT(std::exchange(fill_, nullptr));
  }
  if (bar) {
    // Zen's card has no focus ring around the input.
    if (views::FocusRing* ring = views::FocusRing::Get(bar)) {
      ring->SetColorId(IsCommandCard() ? std::optional<ui::ColorId>(
                                             kColorKoanFloatingUrlBarFocusRing)
                                       : std::nullopt);
      // In the card the location bar looks as with its suggestions open,
      // whether it has any or not (KeepsOmniboxPopupOpenAppearance()): no
      // ring, and its icon and text where the suggestions put them (laid out
      // again by Layout()).
      ring->Refresh();
    }
    bar->InvalidateLayout();
  }
  if (omnibox) {
    // "Search..." in the card, Chromium's text elsewhere.
    omnibox->InstallPlaceholderText();
  }

  if (!paint_as_active_subscription_ && browser_view_->GetWidget()) {
    paint_as_active_subscription_ =
        browser_view_->GetWidget()->RegisterPaintAsActiveChangedCallback(
            base::BindRepeating(&KoanUrlBarController::UpdateGlassCard,
                                base::Unretained(this)));
  }
  UpdateGlassCard();

  if (!is_open()) {
    return;
  }
  ui::Layer* layer = top_container->layer();
  layer->SetRoundedCornerRadius(gfx::RoundedCornersF(CardCornerRadius()));
  layer->SetIsFastRoundedCorner(true);
  layer->SetMasksToBounds(true);
}

void KoanUrlBarController::SetLocationIconHidden(bool hidden) {
  LocationBarView* bar = location_bar();
  LocationIconView* icon = bar ? bar->location_icon_view() : nullptr;
  if (!icon) {
    return;
  }
  if (hidden) {
    // The ink drop first: off, it takes away the layers views gave the icon
    // for it (hover, the open page info bubble), and SetPaintToLayer() below
    // would trip View::DestroyLayerImpl()'s DCHECK on them. The ink drop is
    // drawn beside the icon's layer, so it could not be hidden by opacity.
    views::InkDrop::Get(icon)->SetMode(views::InkDropHost::InkDropMode::OFF);
    // Hidden by opacity, not visibility: the layout is unchanged, and the
    // icon's chip goes with it. The layer is explicit, so no ink drop's layer
    // coming and going takes it away.
    icon->SetPaintToLayer();
    icon->layer()->SetFillsBoundsOpaquely(false);
    icon->layer()->SetOpacity(0.0f);
    // Nothing of the icon can be reached either: no focus, no click, no screen
    // reader.
    icon->SetFocusBehavior(views::View::FocusBehavior::NEVER);
    icon->SetCanProcessEventsWithinSubtree(false);
    icon->GetViewAccessibility().SetIsIgnored(true);
  } else {
    // Upstream never gives this view a layer of its own; views keeps the ink
    // drop's.
    icon->DestroyLayer();
    icon->SetCanProcessEventsWithinSubtree(true);
    icon->GetViewAccessibility().SetIsIgnored(false);
    // Chromium's own state: the icon is inert (no highlight, no focus) while
    // the omnibox is editing or empty (LocationIconView::Update()).
    const bool inert = bar->IsEditingOrEmpty();
    views::InkDrop::Get(icon)->SetMode(
        inert ? views::InkDropHost::InkDropMode::OFF
              : views::InkDropHost::InkDropMode::ON);
    icon->SetFocusBehavior(inert ? views::View::FocusBehavior::NEVER
                                 : views::PlatformStyle::kDefaultFocusBehavior);
  }
}

namespace {

// A glass card's labels (the keyword chip, ...) sit on a translucent fill: no
// subpixel text there (views::Label's DCHECK that its background is opaque).
void SetLabelsSubpixelRendering(views::View* view, bool enabled) {
  if (views::Label* label = views::AsViewClass<views::Label>(view)) {
    label->SetSubpixelRenderingEnabled(enabled);
  }
  for (views::View* child : view->children()) {
    SetLabelsSubpixelRendering(child, enabled);
  }
}

}  // namespace

void KoanUrlBarController::UpdateGlassCard() {
  const views::Widget* widget = browser_view_->GetWidget();
  const bool glass =
      widget && is_open() && IsCommandCard() && IsWindowGlassAllowed() &&
      widget->ShouldPaintAsActive() && g_browser_process &&
      g_browser_process->local_state() &&
      g_browser_process->local_state()->GetBoolean(prefs::kLookAcrylicUrlBar);
  LocationBarView* bar = location_bar();
  if (glass && bar) {
    // Also labels built since (the lazily created ones of the location bar's
    // chips).
    SetLabelsSubpixelRendering(bar, false);
  }
  if (glass == glass_card_) {
    return;
  }
  glass_card_ = glass;
  // Zen's acrylic-urlbar (zen-omnibox.css): the page blurred behind a card
  // filled rgba(20, 20, 20, .92) / rgba(255, 255, 255, .93), at full opacity
  // itself, so its text stays crisp.
  if (ui::Layer* card = browser_view_->top_container()->layer()) {
    card->SetBackgroundBlur(glass ? kFloatingUrlBarBlurRadius : 0.0f);
  }
  if (fill_) {
    fill_->SetGlass(glass);
  }
  if (decoration_) {
    decoration_->SetGlass(glass);
  }
  if (bar) {
    SetLabelsSubpixelRendering(bar, !glass);
  }
  // The location bar and its omnibox take the clear background through
  // AdjustLocationBarBackground() (the location bar refreshes itself; it is in
  // whatever widget the top container is in), and the toolbar and top
  // container through OnGlassLayout(): this window's colours only, so no
  // colour provider is rebuilt and no other view re-themed.
  if (bar) {
    bar->OnThemeChanged();
  }
  browser_view_->InvalidateLayout();
}

void KoanUrlBarController::OnNativeThemeUpdated(
    ui::NativeTheme* observed_theme) {
  UpdateGlassCard();
}

bool KoanUrlBarController::IsFloatingZenCard() const {
  return IsCommandCard() && !look::IsShadcnStyle();
}

bool KoanUrlBarController::IsCommandCard() const {
  return placement_ == Placement::kFloating && features::IsUrlBarEnabled();
}

bool KoanUrlBarController::IsSuggestionsFrameCard() const {
  return IsCommandCard() && look::IsShadcnStyle();
}

float KoanUrlBarController::CardCornerRadius() const {
  if (placement_ != Placement::kFloating) {
    return UrlPillCornerRadius();
  }
  // The suggestions frame's corners (RoundedOmniboxResultsFrame).
  if (IsSuggestionsFrameCard()) {
    return views::LayoutProvider::Get()->GetCornerRadiusMetric(
        ChromeShapeContextTokens::kOmniboxExpandedRadius);
  }
  return FloatingUrlBarCornerRadius();
}

ui::Layer* KoanUrlBarController::card_layer() const {
  return IsCommandCard() ? browser_view_->top_container()->layer() : nullptr;
}

void KoanUrlBarController::Layout() {
  views::View* top_container = browser_view_->top_container();
  ToolbarView* toolbar = browser_view_->toolbar();
  if (!is_open() || laying_out_ || !toolbar || !top_container->parent()) {
    return;
  }
  base::AutoReset<bool> laying_out(&laying_out_, true);
  const gfx::Rect card = CardBounds();
  if (card.IsEmpty()) {
    // The pill went away (e.g. the sidebar collapsed); place it again.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&KoanUrlBarController::OnModeChanged,
                                  weak_factory_.GetWeakPtr()));
    return;
  }
  // Zen's card is the URL field itself: size the card to the location bar
  // and shift the toolbar so the location bar fills it (the rounded mask
  // clips the toolbar's padding). Lay the toolbar out at the card's width
  // first to find where it puts the location bar.
  LocationBarView* bar = location_bar();
  if (!bar) {
    return;
  }
  toolbar->SetBoundsRect(gfx::Rect(card.size()));
  toolbar->DeprecatedLayoutImmediately();
  const gfx::Rect field =
      views::View::ConvertRectToTarget(bar->parent(), toolbar, bar->bounds());
  const int right_padding = toolbar->width() - field.right();
  const bool zen_card = IsFloatingZenCard();
  // shadcn's card is Chromium's suggestions frame while it has suggestions:
  // its input row, with or without them, is that frame's, the location bar
  // inset by the frame's alignment insets.
  const gfx::Insets frame_insets =
      IsSuggestionsFrameCard()
          ? RoundedOmniboxResultsFrame::GetLocationBarAlignmentInsets()
          : gfx::Insets();
  // Zen's text starts kFloatingUrlBarTextInset into the card: move the field
  // right by what the location bar's own insets leave short of that.
  int lead = frame_insets.left();
  if (zen_card && bar->omnibox_view()) {
    views::View* omnibox = bar->omnibox_view();
    const int text_x = views::View::ConvertRectToTarget(
                           omnibox, toolbar, omnibox->GetContentsBounds())
                           .x() -
                       field.x();
    lead = std::max(0, kFloatingUrlBarTextInset - text_x);
  }
  // Zen's input row is 62pt tall (--urlbar-container-height); the field sits
  // in the middle of it, the rest filled with the card's colour (the
  // decoration). Its top is Zen's --zen-urlbar-top, the top of `card`; the
  // input row grows down from there, as Zen's results do.
  const int card_height =
      zen_card ? std::max(field.height(), kFloatingUrlBarInputHeight)
               : field.height() + frame_insets.height();
  const int field_top =
      zen_card ? (card_height - field.height()) / 2 : frame_insets.top();
  // Zen's card holds the suggestions under the input row: the popup's rows
  // are laid out there (AdjustOmniboxPopupBounds()), over the card's surface.
  input_row_height_ = card_height;
  const int results_height =
      zen_card && popup_in_card_ ? popup_results_height_ : 0;
  const gfx::Rect bar_card(
      card.x(), zen_card ? card.y() : card.CenterPoint().y() - card_height / 2,
      card.width(), card_height + results_height);
  top_container->SetBoundsRect(bar_card);
  const int toolbar_x = lead - field.x();
  toolbar->SetBoundsRect(gfx::Rect(
      toolbar_x, -field.y() + field_top,
      card.width() + field.x() + right_padding - lead - frame_insets.right(),
      card.height()));
  toolbar->DeprecatedLayoutImmediately();
  if (card_size_ != bar_card.size()) {
    card_size_ = bar_card.size();
    // BrowserView's layout clips the top container and the toolbar to their
    // size at the end of each pass (BrowserViewLayoutImpl, crbug.com/
    // 390669712). A size change outside that pass (floating out of the pill
    // as you type) needs another one, or the card stays clipped.
    browser_view_->InvalidateLayout();
  }
  if (backdrop_) {
    backdrop_->SetBoundsRect(top_container->parent()->GetLocalBounds());
    backdrop_->SetCard(
        bar_card, CardCornerRadius(), IsSuggestionsFrameCard(),
        IsSuggestionsFrameCard() && bar->GetOmniboxController()->IsPopupOpen());
  }
  if (fill_) {
    fill_->SetBoundsRect(toolbar->GetLocalBounds());
  }
  if (decoration_) {
    decoration_->SetBoundsRect(top_container->GetLocalBounds());
    LocationIconView* icon = bar->location_icon_view();
    decoration_->SetLayout(
        icon && icon->GetVisible()
            ? views::View::ConvertRectToTarget(icon->parent(), top_container,
                                               icon->bounds())
            : gfx::Rect(),
        zen_card ? std::optional<int>(kFloatingUrlBarGlyphInset) : std::nullopt,
        toolbar->bounds(), card_height, results_height > 0);
  }
}

gfx::Rect KoanUrlBarController::CardBounds() const {
  views::View* overlay = browser_view_->top_container()->parent();
  const int height = browser_view_->toolbar()->GetPreferredSize().height();
  if (height <= 0) {
    return gfx::Rect();
  }
  const gfx::Rect area = views::View::ConvertRectToTarget(
      browser_view_, overlay, browser_view_->GetLocalBounds());
  if (placement_ == Placement::kFloating && look::IsShadcnStyle()) {
    // shadcn's command dialog: about 55% of the content width, a little above
    // the middle.
    const int width = area.width() * 55 / 100;
    return gfx::Rect(area.x() + (area.width() - width) / 2,
                     area.y() + area.height() * 3 / 10, width, height);
  }
  if (placement_ == Placement::kFloating) {
    const int width = std::min(area.width() * 2 / 3, kFloatingUrlBarMaxWidth);
    const int centred_height = std::max(kFloatingUrlBarMinHeight, height);
    const int top =
        area.y() + std::max(0, (area.height() - centred_height) / 2);
    return gfx::Rect(area.x() + (area.width() - width) / 2, top, width, height);
  }
  KoanSidebarNavView* nav = compact_mode_->sidebar_nav();
  if (!nav || !IsPillAvailable()) {
    return gfx::Rect();
  }
  views::View* pill = nav->url_pill();
  gfx::Rect pill_bounds =
      views::View::ConvertRectToTarget(pill, overlay, pill->GetLocalBounds());
  // "normal" widens it over the page, away from the sidebar's edge.
  const bool sidebar_on_right = IsSidebarOnRight(browser_view_);
  // Chromium's suggestions frame (a child window on macOS) reaches past the
  // location bar by its alignment inset and shadow: over a pill near the
  // window's edge it started 14pt outside the window (#349), where Zen's
  // results, part of the window, can't go. So the field keeps that far from
  // the window's edge, inside the pill.
  const gfx::Insets popup_outset =
      RoundedOmniboxResultsFrame::GetLocationBarAlignmentInsets() +
      RoundedOmniboxResultsFrame::GetShadowInsets();
  const gfx::Rect window = views::View::ConvertRectToTarget(
      overlay->GetWidget()->GetRootView(), overlay,
      overlay->GetWidget()->GetRootView()->GetLocalBounds());
  const int start = std::max(pill_bounds.x(), window.x() + popup_outset.left());
  const int end =
      std::min(pill_bounds.right(), window.right() - popup_outset.right());
  if (end - start >= pill_bounds.width() / 2) {
    pill_bounds.SetHorizontalBounds(start, end);
  }
  int width = pill_bounds.width();
  if (user_input_in_progress_) {
    const int room =
        sidebar_on_right
            ? pill_bounds.right() -
                  std::max(area.x(), window.x() + popup_outset.left())
            : std::min(area.right(), window.right() - popup_outset.right()) -
                  pill_bounds.x();
    width = std::max(
        width, std::min({area.width() * 9 / 10, kUrlBarOpenMaxWidth, room}));
  }
  // Over the pill, keeping its centre, so it reads as the pill being edited.
  return gfx::Rect(
      sidebar_on_right ? pill_bounds.right() - width : pill_bounds.x(),
      pill_bounds.CenterPoint().y() - height / 2, width, height);
}

void KoanUrlBarController::OnViewVisibilityChanged(views::View* observed_view,
                                                   views::View* starting_view,
                                                   bool visible) {
  // A toolbar view that other code shows while the bar is open: it should
  // be visible afterwards, but not inside the card.
  auto it = restore_.find(observed_view);
  if (observed_view != starting_view || it == restore_.end() ||
      changing_toolbar_visibility_ || !visible) {
    return;
  }
  it->second = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&KoanUrlBarController::HideToolbarSiblings,
                                weak_factory_.GetWeakPtr()));
}

void KoanUrlBarController::OnViewBoundsChanged(views::View* observed_view) {
  // BrowserView's layout puts the top container back at full width.
  Layout();
}

void KoanUrlBarController::OnViewIsDeleting(views::View* observed_view) {
  if (restore_.erase(observed_view)) {
    sibling_observation_.RemoveObservation(observed_view);
  }
  if (top_container_observation_.IsObservingSource(observed_view)) {
    top_container_observation_.Reset();
  }
  if (toolbar_observation_.IsObservingSource(observed_view)) {
    toolbar_observation_.Reset();
  }
}

void KoanUrlBarController::OnKeyEvent(ui::KeyEvent* event) {
  // Only plain keys: Shift+Esc is the task manager, and other modifiers may
  // be bound too.
  constexpr int kModifiers = ui::EF_SHIFT_DOWN | ui::EF_CONTROL_DOWN |
                             ui::EF_ALT_DOWN | ui::EF_COMMAND_DOWN;
  // (Zen's Tab on an empty input, the command palette's ">" mode, and Tab
  // again to leave it, are KoanCommandPalette::OnKeyEvent()'s, a handler on
  // the same omnibox that runs before this one: a second Tab here would put
  // back the ">" it just cleared.)
  // Zen: Esc closes the bar (Chrome's omnibox would first close the
  // suggestions, then revert, then give the page focus).
  if (event->type() == ui::EventType::kKeyPressed &&
      event->key_code() == ui::VKEY_ESCAPE &&
      (event->flags() & kModifiers) == 0 &&
      (is_open() || new_tab_ || glance_edit_)) {
    event->SetHandled();
    // Not while the omnibox dispatches the key to this handler.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&KoanUrlBarController::Close,
                                  weak_factory_.GetWeakPtr()));
  }
}

void CopyCurrentUrl(BrowserView* browser_view, bool markdown) {
  content::WebContents* contents =
      browser_view->browser()->GetTabStripModel()->GetActiveWebContents();
  // Over a Glance card, the Glance page's: Zen's Glance is the selected tab.
  if (KoanBrowserViewController* controller =
          KoanBrowserViewController::From(browser_view);
      controller && controller->glance()->is_open() &&
      !controller->glance()->is_closing()) {
    contents = controller->glance()->contents();
  }
  if (!contents) {
    return;
  }
  // Zen copies the URL without its tracking parameters (#78).
  const GURL page_url = StripTrackingParameters(contents->GetVisibleURL());
  const std::u16string url = base::UTF8ToUTF16(page_url.spec());
  std::u16string text = url;
  if (markdown) {
    std::u16string title = contents->GetTitle();
    if (title.empty()) {
      title = url;
    }
    text = base::StrCat({u"[", title, u"](", url, u")"});
  }
  {
    ui::ScopedClipboardWriter writer(ui::ClipboardBuffer::kCopyPaste);
    writer.WriteText(text);
  }
  // Zen's strings (zen-general.ftl).
  KoanBrowserViewController* controller =
      KoanBrowserViewController::From(browser_view);
  if (!controller) {
    return;
  }
  const std::u16string done =
      markdown ? u"Copied current URL as Markdown!" : u"Copied current URL!";
  // On macOS Zen's toast for a web page's URL can share it
  // (copyCurrentURLToClipboard()).
  if (!markdown && CanSharePage() && page_url.SchemeIsHTTPOrHTTPS()) {
    controller->toast()->ShowWithAction(
        done, kKoanShareIcon, u"Share",
        base::BindOnce(
            [](base::WeakPtr<content::WebContents> contents, const GURL& url) {
              if (contents) {
                SharePage(contents.get(), url);
              }
            },
            contents->GetWeakPtr(), page_url));
    return;
  }
  controller->toast()->Show(done);
}

void CopySelectedTabUrls(BrowserView* browser_view, bool markdown) {
  TabStripModel* model = browser_view->browser()->GetTabStripModel();
  KoanBrowserViewController* controller =
      KoanBrowserViewController::From(browser_view);
  // Over a Glance card the Glance page is the current one.
  const bool glance = controller && controller->glance()->is_open() &&
                      !controller->glance()->is_closing();
  if (glance || model->selection_model().size() < 2) {
    CopyCurrentUrl(browser_view, markdown);
    return;
  }
  // The strip's order is the sidebar's: Essentials, pinned, then the Space's
  // tabs, a split's tabs side by side.
  std::vector<CopiedTab> tabs;
  for (int i = 0; i < model->count(); ++i) {
    content::WebContents* contents = model->GetWebContentsAt(i);
    if (!model->IsTabSelected(i) || !contents) {
      continue;
    }
    const GURL url = StripTrackingParameters(contents->GetVisibleURL());
    tabs.push_back({contents->GetTitle(), url.is_valid()
                                              ? base::UTF8ToUTF16(url.spec())
                                              : std::u16string()});
  }
  size_t count = 0;
  const std::u16string text = FormatCopiedUrls(tabs, markdown, &count);
  if (count < 2) {
    CopyCurrentUrl(browser_view, markdown);
    return;
  }
  {
    ui::ScopedClipboardWriter writer(ui::ClipboardBuffer::kCopyPaste);
    writer.WriteText(text);
  }
  if (controller) {
    // Zen's toast, in the plural (zen-general.ftl has the singular only).
    const std::u16string n = base::NumberToString16(count);
    controller->toast()->Show(
        markdown ? base::StrCat({u"Copied ", n, u" URLs as Markdown!"})
                 : base::StrCat({u"Copied ", n, u" URLs!"}));
  }
}

// The koan_url_bar.h hooks.

void MaybeAdjustOmniboxDisposition(BrowserWindowInterface* browser,
                                   bool is_open_tab_match,
                                   const GURL& destination_url,
                                   WindowOpenDisposition* disposition) {
  if (!browser || *disposition != WindowOpenDisposition::kCurrentTab) {
    return;
  }
  if (features::IsUrlBarEnabled()) {
    BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
    KoanBrowserViewController* controller =
        browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
    // (Also ends the new-tab session, whichever row was taken.)
    const bool new_tab_session =
        controller && controller->url_bar()->TakeNewTabDisposition();
    // What the bar opens from a new-tab session, or from the empty tab
    // (which never navigates: Zen's UrlbarChildController.getWhere), opens
    // in a new tab.
    *disposition = AdjustedOmniboxDisposition(
        *disposition, is_open_tab_match,
        is_open_tab_match && HasOpenTabWithUrl(browser, destination_url),
        new_tab_session || IsEmptyTab(browser->GetActiveTabInterface()));
    if (*disposition != WindowOpenDisposition::kCurrentTab) {
      return;
    }
  }
  // A pinned tab or Essential keeps its site (Zen's getOpenUILinkWhere).
  content::WebContents* active =
      browser->GetTabStripModel()->GetActiveWebContents();
  if (active && IsPinnedForUser(active) &&
      browser->GetProfile()->GetPrefs()->GetBoolean(
          prefs::kOpenPinnedInNewTab) &&
      !StaysOnPinnedSite(active->GetLastCommittedURL(), destination_url)) {
    *disposition = WindowOpenDisposition::kNewForegroundTab;
  }
}

bool SuppressesDefaultUrlBarFocus(BrowserWindowInterface* browser) {
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  return controller && features::IsUrlBarEnabled() &&
         controller->compact_mode()->hides_toolbar() &&
         browser_view->GetProfile()
             ->GetOriginalProfile()
             ->GetPrefs()
             ->GetBoolean(prefs::kUrlBarReplaceNewTab);
}

void OnFocusLocationBarCommand(BrowserWindowInterface* browser) {
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  if (KoanBrowserViewController* controller =
          browser_view ? KoanBrowserViewController::From(browser_view)
                       : nullptr) {
    controller->url_bar()->OnFocusLocationCommand();
  }
}

bool MaybeOpenUrlBarForNewTab(BrowserWindowInterface* browser) {
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  return controller && controller->url_bar()->OpenForNewTab();
}

bool MaybeOpenOmniboxMatchInGlance(BrowserWindowInterface* browser,
                                   const GURL& url,
                                   ui::PageTransition transition,
                                   WindowOpenDisposition disposition,
                                   const std::string& extra_headers) {
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  // New Quick Window's bar (OpenForQuickWindow()): the pick opens in a quick
  // window, except an open tab's row, which switches to it.
  if (controller && controller->url_bar()->TakeQuickWindowPick() &&
      disposition != WindowOpenDisposition::kSwitchToTab &&
      CanOpenQuickWindow(browser->GetProfile())) {
    // Not while the omnibox runs the match. The bar closes first: that gives
    // the focus back to this window's page, and the quick window, shown
    // after it, stays in front with the focus (it opened behind this window
    // on macOS when the bar closed after it).
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<KoanBrowserViewController> controller,
               const GURL& url, ui::PageTransition transition,
               const std::string& extra_headers) {
              if (!controller) {
                return;
              }
              controller->url_bar()->Close();
              OpenQuickWindowFromUrlBar(controller->browser_view()->browser(),
                                        url, transition, extra_headers);
            },
            controller->GetWeakPtr(), url, transition, extra_headers));
    return true;
  }
  if (!controller || !controller->url_bar()->is_glance_edit()) {
    return false;
  }
  // Alt+Enter and the like: a new tab, as from the tab. A background tab
  // keeps the omnibox (and the Glance session) open for the next pick.
  if (disposition != WindowOpenDisposition::kCurrentTab) {
    return false;
  }
  controller->url_bar()->TakeGlanceEdit();
  KoanGlanceController* glance = controller->glance();
  // Glance shows web pages (as it opens only http(s) links); anything else
  // (chrome://, file:, javascript:) goes to the tab, and the card closes.
  if (!url.SchemeIsHTTPOrHTTPS()) {
    glance->PostAction(&KoanGlanceController::Close);
    return false;
  }
  return glance->LoadFromUrlBar(url, transition, extra_headers);
}

bool KeepsReservedCommandsInFullscreen(BrowserWindowInterface* browser) {
  const BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  return browser_view && HidesFullscreenTopChrome(browser_view) &&
         !IsContentFullscreen(browser_view);
}

views::View* GetBubbleAnchorView(const views::View* view) {
  const auto* browser_view = views::AsViewClass<BrowserView>(view);
  if (!browser_view && view && view->GetWidget()) {
    browser_view =
        views::AsViewClass<BrowserView>(view->GetWidget()->client_view());
  }
  KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  return controller ? controller->compact_mode()->GetBubbleAnchor() : nullptr;
}

bool IgnoresFullscreenToolbarToggle(BrowserWindowInterface* browser) {
  const BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  return browser_view && KeepsTopContainerInFullscreen(browser_view);
}

// The URL bar controller of the window `view` belongs to, if any: `view` is
// the location bar or a row of the omnibox popup, whose widget is a child of
// the browser window's. Null for no view (upstream's location_bar_view_ is
// null in some tests and popups) and for windows that aren't Koan's.
KoanUrlBarController* UrlBarOf(const views::View* view) {
  if (!view) {
    return nullptr;
  }
  const views::Widget* widget = view->GetWidget();
  const views::Widget* top_level =
      widget ? widget->GetTopLevelWidget() : nullptr;
  BrowserView* browser_view = top_level
                                  ? BrowserView::GetBrowserViewForNativeWindow(
                                        top_level->GetNativeWindow())
                                  : nullptr;
  KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  return controller ? controller->url_bar() : nullptr;
}

void OnOmniboxChanged(views::View* location_bar, bool user_input_in_progress) {
  if (KoanUrlBarController* url_bar = UrlBarOf(location_bar)) {
    url_bar->OnOmniboxChanged(user_input_in_progress);
  }
}

bool KeepsOmniboxPopupOpenAppearance(const views::View* location_bar) {
  const KoanUrlBarController* url_bar = UrlBarOf(location_bar);
  return url_bar && url_bar->IsCommandCard();
}

bool ShowsCardPlaceholder(views::View* location_bar) {
  KoanUrlBarController* url_bar = UrlBarOf(location_bar);
  return url_bar && url_bar->IsCommandCard();
}

ui::ColorId AdjustOmniboxPlaceholderColorId(views::View* location_bar,
                                            ui::ColorId id) {
  KoanUrlBarController* url_bar = UrlBarOf(location_bar);
  return url_bar && url_bar->IsCommandCard()
             ? ui::ColorId(kColorKoanFloatingUrlBarPlaceholder)
             : id;
}

void AdjustOmniboxPlaceholder(views::View* location_bar, std::u16string& text) {
  KoanUrlBarController* url_bar = UrlBarOf(location_bar);
  if (!url_bar) {
    return;
  }
  // Zen's "Search..." in the card, and in the pill too (not Chromium's AI
  // Mode "Press Tab" hint), unless a search engine's keyword mode has its
  // own placeholder.
  const bool keyword_placeholder = !static_cast<LocationBarView*>(location_bar)
                                        ->GetOmniboxController()
                                        ->edit_model()
                                        ->keyword_placeholder()
                                        .empty();
  if (url_bar->IsCommandCard() ||
      (url_bar->is_open() && !keyword_placeholder)) {
    text = u"Search...";
  }
}

bool HidesPageActionIcons(const views::View* location_bar) {
  const KoanUrlBarController* url_bar = UrlBarOf(location_bar);
  return url_bar && url_bar->is_open();
}

bool HidesBookmarkStar() {
  return features::IsUrlBarEnabled();
}

bool HidesSecurityChipText() {
  return features::IsUrlBarEnabled();
}

bool AdjustLocationIcon(const views::View* icon_view,
                        bool editing_or_empty,
                        ui::ImageModel& icon) {
  if (!editing_or_empty || !features::IsUrlBarEnabled() ||
      !UrlBarOf(icon_view)) {
    return false;
  }
  icon = ui::ImageModel::FromVectorIcon(
      kKoanUrlbarSearchGlassIcon, kColorKoanUrlPillForeground,
      GetLayoutConstant(LayoutConstant::kLocationBarIconSize));
  return true;
}

SkColor AdjustLocationBarBackground(views::View* location_bar, SkColor color) {
  // A quick window's address is part of its one row, in the row's colour
  // (KoanQuickWindowController::StyleRow()).
  if (const views::Widget* widget = location_bar->GetWidget();
      widget && location_bar->GetColorProvider() &&
      IsQuickWindow(BrowserView::GetBrowserViewForNativeWindow(
          widget->GetTopLevelWidget()->GetNativeWindow()))) {
    return location_bar->GetColorProvider()->GetColor(kColorToolbar);
  }
  const KoanUrlBarController* url_bar = UrlBarOf(location_bar);
  return url_bar && url_bar->IsGlassCard() ? SK_ColorTRANSPARENT : color;
}

bool IsGlassUrlBarOpen(const views::View* browser_view) {
  const KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(
                         static_cast<const BrowserView*>(browser_view))
                   : nullptr;
  return controller && controller->url_bar()->IsGlassCard();
}

bool ShowsZenCardRows(const views::View* view) {
  const KoanUrlBarController* url_bar = UrlBarOf(view);
  return url_bar && url_bar->IsFloatingZenCard();
}

bool PaintsOmniboxPopupSurface(LocationBar* location_bar) {
  BrowserWindowInterface* browser =
      location_bar ? location_bar->GetBrowser() : nullptr;
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  return controller && controller->url_bar()->OnOmniboxPopupFrameCreated();
}

void AdjustOmniboxPopupBounds(views::View* location_bar,
                              int results_height,
                              gfx::Rect& bounds) {
  if (KoanUrlBarController* url_bar = UrlBarOf(location_bar)) {
    url_bar->AdjustOmniboxPopupBounds(results_height, bounds);
  }
}

}  // namespace koan
