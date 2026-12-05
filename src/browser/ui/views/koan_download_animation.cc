// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_download_animation.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/toolbar_button_provider.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
#include "components/download/public/common/download_item.h"
#include "components/prefs/pref_service.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/download_item_utils.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/ui/color/koan_color_id.h"
#include "koan/browser/ui/vector_icons/vector_icons.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_compact_mode.h"
#include "koan/browser/ui/views/koan_compact_mode_controller.h"
#include "koan/browser/ui/views/koan_glance_controller.h"
#include "koan/browser/ui/views/koan_sidebar_metrics.h"
#include "koan/browser/ui/views/koan_zen_download_animation.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/shadow_value.h"
#include "ui/gfx/skia_paint_util.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace koan {

namespace {

// The arc and its timing are Zen's (koan_zen_download_animation.h), the
// sizes in koan_sidebar_metrics.h.
constexpr int kArcViewSize = kDownloadArcSize + 2 * kDownloadShadowMargin;
constexpr int kTileViewSize = kDownloadTileSize + 2 * kDownloadShadowMargin;

// The Library button at the bottom of the sidebar (KoanLibraryButton, #64),
// if it is on screen: not while compact mode hides the sidebar.
views::View* FindLibraryButton(views::View* view) {
  if (!view->GetVisible()) {
    return nullptr;
  }
  if (view->GetClassName() == "KoanLibraryButton") {
    return view->IsDrawn() && !view->GetVisibleBounds().IsEmpty() ? view
                                                                  : nullptr;
  }
  for (views::View* child : view->children()) {
    if (views::View* button = FindLibraryButton(child)) {
      return button;
    }
  }
  return nullptr;
}

// Scales `size` about its centre after moving it by (dx, dy).
gfx::Transform MoveAndScale(float dx, float dy, float scale, int size) {
  gfx::Transform transform;
  transform.Translate(dx + size / 2.0f, dy + size / 2.0f);
  transform.Scale(scale, scale);
  transform.Translate(-size / 2.0f, -size / 2.0f);
  return transform;
}

// The flying icon: a ring around a filled circle with the download arrow.
class KoanDownloadArcView : public views::View {
  METADATA_HEADER(KoanDownloadArcView, views::View)

 public:
  // The animation puts it on a layer of its own, which a theme change (the
  // Mode, or the system's light/dark) doesn't repaint (#564).
  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    SchedulePaint();
  }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    const ui::ColorProvider* colors = GetColorProvider();
    const gfx::PointF center(width() / 2.0f, height() / 2.0f);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(colors->GetColor(kColorKoanDownloadArcRing));
    flags.setLooper(gfx::CreateShadowDrawLooper({gfx::ShadowValue(
        gfx::Vector2d(0, kDownloadArcShadowY), kDownloadArcShadowBlur,
        colors->GetColor(kColorKoanDownloadArcShadow))}));
    canvas->DrawCircle(center, kDownloadArcSize / 2.0f, flags);
    flags.setLooper(nullptr);
    flags.setColor(colors->GetColor(kColorKoanDownloadArcCircle));
    canvas->DrawCircle(center, kDownloadArcSize / 2.0f - kDownloadArcRing,
                       flags);
    const int icon_size = (kDownloadArcSize - 2 * kDownloadArcRing) * 7 / 10;
    canvas->DrawImageInt(
        gfx::CreateVectorIcon(vector_icons::kDownloadIcon, icon_size,
                              colors->GetColor(kColorKoanDownloadArcIcon)),
        (width() - icon_size) / 2, (height() - icon_size) / 2);
  }
};

BEGIN_METADATA(KoanDownloadArcView)
END_METADATA

// The downloads tile shown when there is no downloads button to fly to.
class KoanDownloadTileView : public views::View {
  METADATA_HEADER(KoanDownloadTileView, views::View)

 public:
  // The animation puts it on a layer of its own, which a theme change (the
  // Mode, or the system's light/dark) doesn't repaint (#564).
  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    SchedulePaint();
  }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    const ui::ColorProvider* colors = GetColorProvider();
    const gfx::RectF tile(kDownloadShadowMargin, kDownloadShadowMargin,
                          kDownloadTileSize, kDownloadTileSize);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(colors->GetColor(kColorKoanDownloadTile));
    flags.setLooper(gfx::CreateShadowDrawLooper(
        {gfx::ShadowValue(gfx::Vector2d(), kDownloadTileShadowBlur,
                          colors->GetColor(kColorKoanDownloadTileShadow))}));
    canvas->DrawRoundRect(tile, DownloadTileCornerRadius(), flags);
    // Zen's box shows the Library icon: the downloads live there.
    canvas->DrawImageInt(
        gfx::CreateVectorIcon(kKoanLibraryIcon, kDownloadTileIconSize,
                              colors->GetColor(kColorKoanDownloadTileIcon)),
        (width() - kDownloadTileIconSize) / 2,
        (height() - kDownloadTileIconSize) / 2);
  }
};

BEGIN_METADATA(KoanDownloadTileView)
END_METADATA

}  // namespace

KoanDownloadAnimation::KoanDownloadAnimation(BrowserView* browser_view)
    : browser_view_(browser_view) {
  ObserveDownloadsOf(browser_view_->GetProfile());
}

KoanDownloadAnimation::~KoanDownloadAnimation() = default;

void KoanDownloadAnimation::ObserveDownloadsOf(Profile* profile) {
  content::DownloadManager* manager =
      profile ? profile->GetDownloadManager() : nullptr;
  if (manager && !download_manager_observations_.IsObservingSource(manager)) {
    download_manager_observations_.AddObservation(manager);
  }
}

bool KoanDownloadAnimation::IsEnabled() const {
  return features::IsDownloadAnimationEnabled() &&
         browser_view_->GetProfile()->GetPrefs()->GetBoolean(
             prefs::kDownloadAnimation);
}

void KoanDownloadAnimation::OnAddedToWidget() {
  // Presses on the browser's own views; the page reports its own
  // (OnPagePressed).
  if (!root_view_ && browser_view_->GetWidget()) {
    root_view_ = browser_view_->GetWidget()->GetRootView();
    root_view_->AddPreTargetHandler(this);
  }
}

void KoanDownloadAnimation::OnBrowserViewLayout() {
  LayoutOverlay();
}

void KoanDownloadAnimation::OnBrowserViewDestroying() {
  download_manager_observations_.RemoveAllObservations();
  if (root_view_) {
    std::exchange(root_view_, nullptr)->RemovePreTargetHandler(this);
  }
  tile_timer_.Stop();
  tile_ = nullptr;
  overlay_.reset();
}

void KoanDownloadAnimation::OnDownloadCreated(content::DownloadManager* manager,
                                              download::DownloadItem* item) {
  // Downloads loaded from history arrive here too.
  // Not with reduced motion (Chrome's own animation doesn't run then either).
  if (item->GetState() != download::DownloadItem::IN_PROGRESS || !IsEnabled() ||
      !gfx::Animation::ShouldRenderRichAnimation() || !IsForThisWindow(item)) {
    return;
  }
  Play();
}

void KoanDownloadAnimation::ManagerGoingDown(
    content::DownloadManager* manager) {
  download_manager_observations_.RemoveObservation(manager);
}

void KoanDownloadAnimation::OnMouseEvent(ui::MouseEvent* event) {
  if (event->type() != ui::EventType::kMousePressed) {
    return;
  }
  // The root view's coordinates are the widget's.
  gfx::Point point = event->root_location();
  views::View::ConvertPointFromWidget(browser_view_, &point);
  last_press_ = point;
}

void KoanDownloadAnimation::OnPagePressed(const gfx::Point& point_in_screen) {
  gfx::Point point = point_in_screen;
  views::View::ConvertPointFromScreen(browser_view_, &point);
  last_press_ = point;
}

bool KoanDownloadAnimation::IsForThisWindow(
    download::DownloadItem* item) const {
  content::WebContents* contents =
      content::DownloadItemUtils::GetWebContents(item);
  if (!contents) {
    return browser_view_->IsActive();
  }
  if (browser_view_->browser()->GetTabStripModel()->GetIndexOfWebContents(
          contents) != TabStripModel::kNoTab) {
    return true;
  }
  const KoanBrowserViewController* controller =
      KoanBrowserViewController::From(browser_view_);
  return controller && controller->glance()->contents() == contents;
}

void KoanDownloadAnimation::Play() {
  if (!browser_view_->GetWidget() ||
      browser_view_->GetLocalBounds().IsEmpty()) {
    return;
  }
  // Like Zen, nothing to fly from without a press (e.g. a keyboard
  // shortcut).
  if (!last_press_) {
    return;
  }
  const gfx::Point start = *last_press_;

  // Zen's targets, in order: the Library button, the downloads button, else
  // the tile.
  const KoanBrowserViewController* controller =
      KoanBrowserViewController::From(browser_view_);
  views::View* sidebar = browser_view_->tab_strip_view();
  views::View* button = sidebar ? FindLibraryButton(sidebar) : nullptr;
  if (!button) {
    const bool toolbar_shown =
        !controller || !controller->compact_mode()->hides_toolbar() ||
        controller->compact_mode()->is_toolbar_revealed();
    ToolbarButtonProvider* provider = browser_view_->toolbar_button_provider();
    button =
        provider && toolbar_shown ? provider->GetDownloadButton() : nullptr;
  }
  gfx::Point end;
  if (button && button->IsDrawn()) {
    end = button->GetLocalBounds().CenterPoint();
    views::View::ConvertPointToTarget(button, browser_view_, &end);
  } else {
    ShowTile();
    end = TileBounds().CenterPoint();
  }
  PlayArc(start, end);
}

views::View* KoanDownloadAnimation::EnsureOverlay() {
  if (!overlay_) {
    views::Widget::InitParams params(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET,
        views::Widget::InitParams::TYPE_CONTROL);
    params.parent = browser_view_->GetWidget()->GetNativeView();
    params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
    params.accept_events = false;
    params.activatable = views::Widget::InitParams::Activatable::kNo;
    params.name = "KoanDownloadAnimation";
    overlay_ = std::make_unique<views::Widget>();
    overlay_->Init(std::move(params));
    overlay_->SetContentsView(std::make_unique<views::View>());
    LayoutOverlay();
    overlay_->ShowInactive();
  }
  return overlay_->GetContentsView();
}

void KoanDownloadAnimation::LayoutOverlay() {
  if (overlay_) {
    overlay_->SetBounds(
        browser_view_->ConvertRectToWidget(browser_view_->GetLocalBounds()));
  }
}

void KoanDownloadAnimation::PlayArc(const gfx::Point& start,
                                    const gfx::Point& end) {
  views::View* overlay = EnsureOverlay();
  views::View* icon =
      overlay->AddChildView(std::make_unique<KoanDownloadArcView>());
  icon->SetBounds(start.x() - kArcViewSize / 2, start.y() - kArcViewSize / 2,
                  kArcViewSize, kArcViewSize);
  icon->SetPaintToLayer();
  icon->layer()->SetFillsBoundsOpaquely(false);

  // Arc towards the side with more room. Layer transforms aren't mirrored
  // in a right-to-left UI, the views' positions are.
  const float dx = (end.x() - start.x()) * (base::i18n::IsRTL() ? -1.0f : 1.0f);
  const DownloadArc arc =
      ComputeDownloadArc(dx, end.y() - start.y(), std::min(start.y(), end.y()),
                         overlay->height() - std::max(start.y(), end.y()));
  DownloadArcFrame frame = GetDownloadArcFrame(arc, 0);
  icon->layer()->SetTransform(
      MoveAndScale(frame.x, frame.y, frame.scale, kArcViewSize));
  icon->layer()->SetOpacity(frame.opacity);

  ++running_;
  views::AnimationBuilder builder;
  builder
      .OnEnded(base::BindOnce(&KoanDownloadAnimation::OnAnimationDone,
                              weak_factory_.GetWeakPtr()))
      .OnAborted(base::BindOnce(&KoanDownloadAnimation::OnAnimationDone,
                                weak_factory_.GetWeakPtr()));
  views::AnimationSequenceBlock* block = &builder.Once();
  for (int step = 1; step <= kDownloadArcSteps; ++step) {
    // The whole flight eases with cubic-bezier(0.37, 0, 0.63, 1), a sine.
    frame = GetDownloadArcFrame(
        arc, static_cast<float>(gfx::Tween::CalculateValue(
                 gfx::Tween::SMOOTH_IN_OUT,
                 static_cast<double>(step) / kDownloadArcSteps)));
    if (step > 1) {
      block = &block->Then();
    }
    block->SetDuration(kDownloadArcDuration / kDownloadArcSteps)
        .SetTransform(icon,
                      MoveAndScale(frame.x, frame.y, frame.scale, kArcViewSize))
        .SetOpacity(icon, frame.opacity);
  }
}

void KoanDownloadAnimation::ShowTile() {
  if (tile_ && !tile_leaving_) {
    // Already there: stay a while longer.
    if (tile_timer_.IsRunning()) {
      tile_timer_.Reset();
    }
    return;
  }
  if (tile_) {
    // On its way out: come back from where it is. Its exit, aborted, is
    // counted out by OnAnimationDone().
    tile_leaving_ = false;
    tile_->layer()->GetAnimator()->AbortAllAnimations();
    ++running_;
    AnimateTileIn();
    return;
  }
  views::View* overlay = EnsureOverlay();
  tile_ = overlay->AddChildView(std::make_unique<KoanDownloadTileView>());
  gfx::Rect bounds = TileBounds();
  bounds.Outset(kDownloadShadowMargin);
  tile_->SetBoundsRect(bounds);
  tile_->SetPaintToLayer();
  tile_->layer()->SetFillsBoundsOpaquely(false);
  tile_->layer()->SetTransform(MoveAndScale(TileOffset(kDownloadTileOutside), 0,
                                            kDownloadTileOutsideScale,
                                            kTileViewSize));

  ++running_;
  AnimateTileIn();
}

void KoanDownloadAnimation::AnimateTileIn() {
  views::AnimationBuilder()
      .OnEnded(base::BindOnce(
          [](base::WeakPtr<KoanDownloadAnimation> self) {
            if (self) {
              self->tile_timer_.Start(FROM_HERE, kDownloadTileHold, self.get(),
                                      &KoanDownloadAnimation::HideTile);
            }
          },
          weak_factory_.GetWeakPtr()))
      .OnAborted(base::BindOnce(&KoanDownloadAnimation::OnAnimationDone,
                                weak_factory_.GetWeakPtr()))
      .Once()
      .SetDuration(kDownloadTileIn)
      .SetTransform(tile_.get(),
                    MoveAndScale(TileOffset(kDownloadTileOvershoot), 0,
                                 kDownloadTileOvershootScale, kTileViewSize),
                    gfx::Tween::EASE_OUT)
      .SetOpacity(tile_.get(), 1, gfx::Tween::EASE_OUT)
      .Then()
      .SetDuration(kDownloadTileSettle)
      .SetTransform(tile_.get(), MoveAndScale(0, 0, 1, kTileViewSize),
                    gfx::Tween::EASE_IN_OUT);
}

void KoanDownloadAnimation::HideTile() {
  if (!tile_) {
    return;
  }
  tile_leaving_ = true;
  views::AnimationBuilder()
      .OnEnded(base::BindOnce(&KoanDownloadAnimation::OnAnimationDone,
                              weak_factory_.GetWeakPtr()))
      .OnAborted(base::BindOnce(&KoanDownloadAnimation::OnAnimationDone,
                                weak_factory_.GetWeakPtr()))
      .Once()
      .SetDuration(kDownloadTilePress)
      .SetTransform(tile_.get(),
                    MoveAndScale(0, 0, kDownloadTilePressScale, kTileViewSize),
                    gfx::Tween::EASE_IN)
      .Then()
      .SetDuration(kDownloadTileOut)
      .SetTransform(tile_.get(),
                    MoveAndScale(TileOffset(kDownloadTileOutside), 0,
                                 kDownloadTileOutsideScale, kTileViewSize),
                    gfx::Tween::EASE_IN_2)
      .SetOpacity(tile_.get(), 0.0f, gfx::Tween::EASE_IN_2);
}

gfx::Rect KoanDownloadAnimation::TileBounds() const {
  // On the sidebar's side (Zen's tabs-on-the-right check).
  const int x =
      IsSidebarOnRight(browser_view_)
          ? browser_view_->width() - kDownloadTileEdge - kDownloadTileSize
          : kDownloadTileEdge;
  return gfx::Rect(
      x, browser_view_->height() - kDownloadTileEdge - kDownloadTileSize,
      kDownloadTileSize, kDownloadTileSize);
}

float KoanDownloadAnimation::TileOffset(int edge_distance) const {
  // Towards the window's edge on screen (layer transforms aren't mirrored).
  const bool screen_right =
      IsSidebarOnRight(browser_view_) != base::i18n::IsRTL();
  return (kDownloadTileEdge - edge_distance) * (screen_right ? 1.0f : -1.0f);
}

void KoanDownloadAnimation::OnAnimationDone() {
  // Called from the compositor animation's own callbacks: tear down once it
  // has unwound.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<KoanDownloadAnimation> self) {
                       if (self && --self->running_ <= 0) {
                         self->running_ = 0;
                         self->tile_timer_.Stop();
                         self->tile_ = nullptr;
                         self->tile_leaving_ = false;
                         self->overlay_.reset();
                       }
                     },
                     weak_factory_.GetWeakPtr()));
}

}  // namespace koan
