// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// Contains material ported from Zen Browser, Copyright the Zen Browser
// contributors (https://github.com/zen-browser/desktop), MPL-2.0:
//   ZenLibrary.mjs (open/close spring, toggle, unmounting)
// Koan's changes, Copyright 2026 The Koan Authors, are under the same
// licence.

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/i18n/rtl.h"
#include "base/strings/strcat.h"
#include "base/time/time.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/koan_shortcut_table.h"
#include "koan/browser/ui/color/koan_color_id.h"
#include "koan/browser/ui/vector_icons/vector_icons.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_compact_mode.h"
#include "koan/browser/ui/views/koan_compact_mode_controller.h"
#include "koan/browser/ui/views/koan_library.h"
#include "koan/browser/ui/views/koan_library_motion.h"
#include "koan/browser/ui/views/koan_library_view.h"
#include "koan/browser/ui/views/koan_shortcuts.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/event_handler.h"
#include "ui/events/event_utils.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation_container.h"
#include "ui/gfx/geometry/cubic_bezier.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/geometry/transform_util.h"
#include "ui/gfx/geometry/vector2d_f.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/compositor_animation_runner.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view_tracker.h"
#include "ui/views/widget/root_view.h"
#include "ui/views/widget/widget.h"

#if BUILDFLAG(IS_MAC)
#include "koan/browser/ui/views/koan_library_mouse_mac.h"
#endif

namespace koan {

namespace {

// Zen's spring for opening and closing (LibrarySpring()) has settled by then.
constexpr base::TimeDelta kSlideDuration = base::Milliseconds(450);
// Zen: transition: width 0.3s cubic-bezier(.36, .06, 0, .94).
constexpr base::TimeDelta kResizeDuration = base::Milliseconds(300);
// Zen unmounts the closed library's sections after 30s.
constexpr base::TimeDelta kCleanupDelay = base::Seconds(30);
// The library never covers more than 95% of the window (95vw).
constexpr float kMaxWidthFraction = 0.95f;

const char* SectionPrefValue(LibrarySection section) {
  switch (section) {
    case LibrarySection::kDownloads:
      return "downloads";
    case LibrarySection::kSpaces:
      return "spaces";
    case LibrarySection::kHistory:
      return "history";
  }
  return "history";
}

LibrarySection SectionFromPref(const std::string& value) {
  if (value == "downloads") {
    return LibrarySection::kDownloads;
  }
  if (value == "spaces") {
    return LibrarySection::kSpaces;
  }
  return LibrarySection::kHistory;
}

// The Library button at the bottom of the sidebar.
class KoanLibraryButton : public views::ImageButton {
  METADATA_HEADER(KoanLibraryButton, views::ImageButton)

 public:
  explicit KoanLibraryButton(KoanLibraryController* library)
      : views::ImageButton(
            base::BindRepeating(&KoanLibraryController::Toggle,
                                base::Unretained(library),
                                std::optional<LibrarySection>())),
        browser_view_(library->browser_view()) {
    SetImageModel(STATE_NORMAL,
                  ui::ImageModel::FromVectorIcon(
                      kKoanLibraryIcon, kColorKoanLibraryForeground,
                      library::kLibraryButtonIconSize));
    SetImageHorizontalAlignment(ALIGN_CENTER);
    SetImageVerticalAlignment(ALIGN_MIDDLE);
    SetPreferredSize(
        gfx::Size(library::kLibraryButtonSize, library::kLibraryButtonSize));
    SetBackground(library::CreateStateBackground(
        std::nullopt, kColorKoanLibraryPillHovered, library::SmallRadius()));
    GetViewAccessibility().SetName(u"Library");
    RefreshTooltip();
  }

  // views::View: the tooltip follows the key, which can be changed in
  // settings.
  void OnMouseEntered(const ui::MouseEvent& event) override {
    RefreshTooltip();
    views::ImageButton::OnMouseEntered(event);
  }
  void OnFocus() override {
    RefreshTooltip();
    views::ImageButton::OnFocus();
  }

 private:
  // The key the user has for it, e.g. "Library (Alt+⇧+L)".
  void RefreshTooltip() {
    KoanBrowserViewController* controller =
        KoanBrowserViewController::From(browser_view_);
    const std::optional<ui::Accelerator> accelerator =
        controller ? controller->shortcuts()->GetAccelerator(
                         shortcuts::Action::kLibrary)
                   : std::nullopt;
    SetTooltipText(
        accelerator ? base::StrCat({u"Library (",
                                    shortcuts::DisplayText(*accelerator), u")"})
                    : u"Library");
  }

  // The button's window, which outlives it.
  const raw_ptr<BrowserView> browser_view_;
};

BEGIN_METADATA(KoanLibraryButton)
END_METADATA

// The open panel covers the sidebar, so the touchpad's horizontal swipes over
// it go to the Spaces' swipe as the sidebar's do (Zen listens on the library
// too): swiping back closes it. macOS sends the mouse wheel as scroll events
// too; only a wheel has ticks, and it stays the panel's. On Linux (a wheel is
// a wheel event there) this is also where the rest of a swipe that opens the
// panel goes once the panel is under the fingers: Aura sends each scroll event
// to the window under the pointer, the panel's child window.
class LibrarySwipeHandler : public ui::EventHandler {
 public:
  explicit LibrarySwipeHandler(BrowserView* browser_view)
      : browser_view_(browser_view) {}

  // ui::EventHandler:
  void OnScrollEvent(ui::ScrollEvent* event) override {
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
#if BUILDFLAG(IS_MAC)
    if (event->type() == ui::EventType::kScroll && event->HasNativeEvent() &&
        !ui::GetMouseWheelTick120ths(event->native_event()).IsZero()) {
      return;
    }
#endif
    KoanBrowserViewController* controller =
        KoanBrowserViewController::From(browser_view_);
    if (controller && controller->workspaces() &&
        controller->workspaces()->OnSwipeScroll(*event)) {
      event->SetHandled();
      event->StopPropagation();
    }
#endif
  }

 private:
  const raw_ptr<BrowserView> browser_view_;
};

}  // namespace

KoanLibraryController::KoanLibraryController(BrowserView* browser_view)
    : browser_view_(browser_view),
      section_(
          SectionFromPref(browser_view->GetProfile()->GetPrefs()->GetString(
              prefs::kLibraryLastSection))) {
  slide_.SetDuration(kSlideDuration);
  resize_.SetDuration(kResizeDuration);
  if (IsAvailable()) {
    browser_view_->browser()->GetTabStripModel()->AddObserver(this);
  }
}

KoanLibraryController::~KoanLibraryController() = default;

bool KoanLibraryController::IsAvailable() const {
  // Normal windows of a regular profile: an incognito window has no history
  // or downloads of its own to show.
  return features::IsLibraryEnabled() && browser_view_->GetIsNormalType() &&
         !browser_view_->GetProfile()->IsOffTheRecord();
}

void KoanLibraryController::Toggle(std::optional<LibrarySection> section) {
  if (!IsAvailable()) {
    return;
  }
  if (!section) {
    open_ ? Close() : Open();
    return;
  }
  if (open_ && section_ == *section) {
    Close();
    return;
  }
  ShowSection(*section);
  Open();
}

void KoanLibraryController::Open() {
  if (!IsAvailable()) {
    return;
  }
  swiping_ = false;
  if (open_) {
    view_->OnOpened();
    return;
  }
  open_ = true;
  cleanup_timer_.Stop();
  if (!widget_) {
    CreateWidget();
  }
  view_->ShowSection(section_);
  width_ = GetTargetWidth();
  resize_.Stop();
  LayoutWidget();
  widget_->Show();
  SetEscapeRegistered(true);
  AnimateTo(1);
  view_->OnOpened();
}

void KoanLibraryController::Close() {
  swiping_ = false;
  if (!open_) {
    return;
  }
  open_ = false;
  SetEscapeRegistered(false);
  // Give the keyboard back to the page if the library had it.
  views::FocusManager* focus_manager = browser_view_->GetFocusManager();
  if (focus_manager && focus_manager->GetFocusedView() &&
      focus_manager->GetFocusedView()->GetWidget() == widget_.get()) {
    if (content::WebContents* contents = browser_view_->browser()
                                             ->GetTabStripModel()
                                             ->GetActiveWebContents()) {
      contents->Focus();
    }
  }
  AnimateTo(0);
}

void KoanLibraryController::ShowSection(LibrarySection section) {
  section_ = section;
  browser_view_->GetProfile()->GetPrefs()->SetString(prefs::kLibraryLastSection,
                                                     SectionPrefValue(section));
  if (view_) {
    view_->ShowSection(section);
  }
}

double KoanLibraryController::StartSwipe() {
  if (!IsAvailable()) {
    return 0;
  }
  swiping_ = true;
  // The spring stops where it is: the fingers take over from there.
  slide_.Stop();
  cleanup_timer_.Stop();
  if (!widget_) {
    CreateWidget();
  }
  if (!widget_->IsVisible()) {
    view_->ShowSection(section_);
    width_ = GetTargetWidth();
    resize_.Stop();
    LayoutWidget();
    widget_->Show();
  }
  return progress_;
}

void KoanLibraryController::SwipeTo(double progress) {
  if (swiping_) {
    SetProgress(progress);
  }
}

void KoanLibraryController::EndSwipe(bool open) {
  if (!swiping_) {
    return;
  }
  swiping_ = false;
  if (open) {
    // Open() springs on from where the fingers left it.
    open_ ? AnimateTo(1) : Open();
  } else {
    open_ ? Close() : AnimateTo(0);
  }
}

bool KoanLibraryController::IsOnScreenRight() const {
  return IsSidebarOnRight(browser_view_) != base::i18n::IsRTL();
}

void KoanLibraryController::KeepOpenWhile(base::OnceClosure open_tab) {
  keeping_open_ = true;
  std::move(open_tab).Run();
  keeping_open_ = false;
}

void KoanLibraryController::OnPreferredWidthChanged() {
  if (!widget_) {
    return;
  }
  const int target = GetTargetWidth();
  if (target == width_to_ && resize_.is_animating()) {
    return;
  }
  if (!open_ || slide_.is_animating() || !widget_->IsVisible()) {
    resize_.Stop();
    width_ = target;
    LayoutWidget();
    return;
  }
  resize_.Stop();
  if (gfx::Animation::PrefersReducedMotion()) {
    width_ = target;
    LayoutWidget();
    return;
  }
  width_from_ = width_;
  width_to_ = target;
  // The widget takes the width the resize needs once, now; the steps only
  // change its layer's clip (GetLibraryClip(), #729).
  resize_widget_width_ = GetLibraryResizeWidgetWidth(widget_bounds_.width(),
                                                     width_from_, width_to_);
  UseCompositorFrames();
  resize_.Start();
  LayoutWidget();
}

void KoanLibraryController::OnBrowserViewLayout() {
  if (widget_ && widget_->IsVisible()) {
    if (!resize_.is_animating()) {
      width_ = GetTargetWidth();
    }
    LayoutWidget();
  }
}

void KoanLibraryController::OnBrowserViewDestroying() {
  browser_view_->browser()->GetTabStripModel()->RemoveObserver(this);
  swiping_ = false;
  SetEscapeRegistered(false);
  slide_.Stop();
  resize_.Stop();
  // (The sidebar goes with the window: its children keep their layers.)
  sidebar_layered_.clear();
  DestroyWidget();
}

void KoanLibraryController::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  // Zen closes the library when a tab opens, unless the library opened it
  // in the background itself.
  if (open_ && !keeping_open_ &&
      change.type() == TabStripModelChange::kInserted) {
    Close();
  }
}

void KoanLibraryController::AnimationProgressed(
    const gfx::Animation* animation) {
  if (animation == &slide_) {
    const double t = slide_.GetCurrentValue() * kSlideDuration.InSecondsF();
    SetProgress(from_ + (target_ - from_) * LibrarySpring(t));
  } else if (animation == &resize_) {
    const double eased =
        gfx::CubicBezier(0.36, 0.06, 0, 0.94).Solve(resize_.GetCurrentValue());
    width_ = std::lround(width_from_ + (width_to_ - width_from_) * eased);
    // The widget stays as it is (LayoutWidget() set it as the resize
    // started): only what of it shows changes.
    SetProgress(progress_);
  }
}

void KoanLibraryController::AnimationEnded(const gfx::Animation* animation) {
  if (animation == &slide_) {
    Finish();
  } else if (animation == &resize_) {
    // The widget takes the new width (it shrinks only now).
    width_ = width_to_;
    LayoutWidget();
  }
}

bool KoanLibraryController::AcceleratorPressed(
    const ui::Accelerator& accelerator) {
  if (!open_) {
    return false;
  }
  // A section may use Esc itself (to stop renaming a space).
  if (view_ && view_->HandleEscape()) {
    return true;
  }
  Close();
  return true;
}

bool KoanLibraryController::CanHandleAccelerators() const {
  return open_;
}

void KoanLibraryController::CreateWidget() {
  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_CONTROL);
  params.parent = browser_view_->GetWidget()->GetNativeView();
  params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
  params.name = "KoanLibrary";
  widget_ = std::make_unique<views::Widget>();
  widget_->Init(std::move(params));
  view_ = widget_->SetContentsView(std::make_unique<KoanLibraryView>(this));
  // On macOS a control widget is shown by Init()
  // (NativeWidgetMacNSWindowHost::InitWindow()): hidden until Open() or
  // StartSwipe() lays it out.
  widget_->Hide();
  // The panel slides in from the window's edge, not from beyond it.
  widget_->GetLayer()->SetMasksToBounds(true);
  if (!swipe_handler_) {
    swipe_handler_ = std::make_unique<LibrarySwipeHandler>(browser_view_);
  }
  widget_->GetRootView()->AddPreTargetHandler(
      swipe_handler_.get(), ui::EventTarget::Priority::kSystem);
#if BUILDFLAG(IS_MAC)
  mouse_ = KoanLibraryMouse::Create(widget_->GetNativeWindow());
#endif
}

void KoanLibraryController::DestroyWidget() {
  cleanup_timer_.Stop();
  view_ = nullptr;
#if BUILDFLAG(IS_MAC)
  mouse_.reset();
#endif
  if (widget_) {
    widget_->GetRootView()->RemovePreTargetHandler(swipe_handler_.get());
    widget_->CloseNow();
    widget_.reset();
  }
  widget_bounds_ = gfx::Rect();
  progress_ = 0;
}

void KoanLibraryController::AnimateTo(double target) {
  slide_.Stop();
  UseCompositorFrames();
  from_ = progress_;
  target_ = target;
  if (gfx::Animation::PrefersReducedMotion()) {
    Finish();
    return;
  }
  slide_.Start();
}

void KoanLibraryController::UseCompositorFrames() {
  // The spring and the resize step with the window's frames (at the
  // display's rate, e.g. 120 Hz on ProMotion) rather than on a 60 Hz timer.
  // Only layers' transforms, opacities and clips change on each step
  // (SetProgress()): nothing is laid out.
  if (frames_container_ || !browser_view_->GetWidget() ||
      !browser_view_->GetWidget()->GetCompositor()) {
    return;
  }
  frames_container_ = base::MakeRefCounted<gfx::AnimationContainer>();
  frames_container_->SetAnimationRunner(
      std::make_unique<views::CompositorAnimationRunner>(
          browser_view_->GetWidget()));
  slide_.SetContainer(frames_container_.get());
  resize_.SetContainer(frames_container_.get());
}

void KoanLibraryController::SetProgress(double progress) {
  progress_ = progress;
  if (!view_) {
    return;
  }
  views::View* sidebar = GetSidebar();
  float extent = 0;
  if (sidebar) {
    // How far it reaches in from the Library's edge of the window.
    const gfx::Rect bounds =
        sidebar->ConvertRectToWidget(sidebar->GetLocalBounds());
    const gfx::Rect area = GetArea();
    extent = static_cast<float>(on_screen_right_ ? area.right() - bounds.x()
                                                 : bounds.right() - area.x());
  }
  KoanBrowserViewController* controller =
      KoanBrowserViewController::From(browser_view_);
  const bool compact = controller && controller->compact_mode() &&
                       controller->compact_mode()->hides_sidebar();
  const LibraryMotion motion =
      GetLibraryMotion(static_cast<float>(progress), static_cast<float>(width_),
                       extent, compact);
  // It comes in from the sidebar's side of the window.
  const float outward = on_screen_right_ ? 1.f : -1.f;
  gfx::Transform transform;
  transform.Translate(outward * motion.panel_offset, 0);
  view_->layer()->SetTransform(transform);
  view_->layer()->SetOpacity(motion.panel_opacity);
  // What of the widget shows: the panel's width from the Library's edge (the
  // widget may be wider while the width eases), less how far it has slid
  // towards that edge. On Aura the clip also bounds where the widget takes
  // events; on the Mac the panel ignores those outside it.
  const gfx::Rect clip = GetLibraryClip(widget_bounds_.size(), width_,
                                        motion.panel_offset, on_screen_right_);
  widget_->GetLayer()->SetClipRect(clip);
  view_->SetShownBounds(clip);
#if BUILDFLAG(IS_MAC)
  // (On the left the widget is wider than the panel only while the width
  // eases, as on Linux, and takes all its events.)
  if (mouse_) {
    mouse_->SetShownBounds(on_screen_right_ ? clip : gfx::Rect());
  }
#endif
  if (sidebar) {
    MoveSidebar(sidebar, motion);
  }
}

views::View* KoanLibraryController::GetSidebar() const {
  views::View* sidebar = browser_view_->tab_strip_view();
  return sidebar && sidebar->GetVisible() && sidebar->width() > 0 &&
                 sidebar->GetClassName() == "VerticalTabStripRegionView"
             ? sidebar
             : nullptr;
}

void KoanLibraryController::MoveSidebar(views::View* sidebar,
                                        const LibraryMotion& motion) {
  const bool at_rest = motion.sidebar_offset == 0 &&
                       motion.sidebar_scale == 1 && motion.sidebar_opacity == 1;
  if (at_rest && sidebar_layered_.empty()) {
    return;
  }
  // The sidebar's children, not the sidebar itself: compact mode slides the
  // sidebar's own layer in and out (koan_sidebar_animation.h), and the two
  // add up. Each gets a layer for as long as the Library moves the sidebar
  // (RestoreSidebar()).
  const float outward = on_screen_right_ ? 1.f : -1.f;
  const gfx::PointF center(sidebar->width() / 2.f, sidebar->height() / 2.f);
  for (views::View* child : sidebar->children()) {
    if (!child->layer()) {
      if (!child->GetVisible() || at_rest) {
        continue;
      }
      child->SetPaintToLayer();
      child->layer()->SetFillsBoundsOpaquely(false);
      sidebar_layered_.push_back(std::make_unique<views::ViewTracker>(child));
    }
    // Scaled about the sidebar's centre (Zen's toolbox transform-origin), in
    // the child's layer's terms.
    gfx::Transform transform;
    transform.Translate(outward * motion.sidebar_offset * sidebar->width(), 0);
    gfx::Transform scale;
    scale.Scale(motion.sidebar_scale, motion.sidebar_scale);
    transform.PreConcat(gfx::TransformAboutPivot(
        center - gfx::Vector2dF(child->GetMirroredX(), child->y()), scale));
    child->layer()->SetTransform(transform);
    child->layer()->SetOpacity(motion.sidebar_opacity);
  }
}

void KoanLibraryController::RestoreSidebar() {
  // (Also a sidebar hidden since: it comes back at rest.)
  views::View* sidebar = browser_view_->tab_strip_view();
  if (sidebar && sidebar->GetClassName() == "VerticalTabStripRegionView") {
    MoveSidebar(sidebar, LibraryMotion());
  }
  for (const std::unique_ptr<views::ViewTracker>& tracker :
       std::exchange(sidebar_layered_, {})) {
    if (views::View* view = tracker->view(); view && view->layer()) {
      view->DestroyLayer();
    }
  }
}

void KoanLibraryController::Finish() {
  SetProgress(target_);
  if (target_ == 0) {
    RestoreSidebar();
  }
  if (target_ == 0 && widget_) {
    widget_->Hide();
    ScheduleCleanup();
  }
}

base::ScopedClosureRunner KoanLibraryController::KeepAlive() {
  ++keep_alive_count_;
  cleanup_timer_.Stop();
  return base::ScopedClosureRunner(base::BindOnce(
      &KoanLibraryController::ReleaseKeepAlive, weak_factory_.GetWeakPtr()));
}

void KoanLibraryController::ReleaseKeepAlive() {
  --keep_alive_count_;
  if (!open_ && widget_) {
    ScheduleCleanup();
  }
}

void KoanLibraryController::ScheduleCleanup() {
  if (keep_alive_count_ > 0) {
    return;
  }
  cleanup_timer_.Start(FROM_HERE, kCleanupDelay,
                       base::BindOnce(&KoanLibraryController::DestroyWidget,
                                      weak_factory_.GetWeakPtr()));
}

gfx::Rect KoanLibraryController::GetArea() const {
  views::View* contents = browser_view_->contents_container();
  gfx::Rect area = contents->ConvertRectToWidget(contents->GetLocalBounds());
  // With the sidebar shown, from its top (in single toolbar mode it starts
  // above the page's card).
  views::View* sidebar = browser_view_->tab_strip_view();
  if (sidebar && sidebar->GetVisible() && sidebar->width() > 0 &&
      sidebar->GetClassName() == "VerticalTabStripRegionView") {
    area.Union(sidebar->ConvertRectToWidget(sidebar->GetLocalBounds()));
  }
  const gfx::Rect window =
      browser_view_->ConvertRectToWidget(browser_view_->GetLocalBounds());
  area.SetHorizontalBounds(window.x(), window.right());
  return area;
}

int KoanLibraryController::GetMaxWidth() const {
  return std::lround(GetArea().width() * kMaxWidthFraction);
}

int KoanLibraryController::GetTargetWidth() const {
  const int preferred = view_ ? view_->GetPreferredWidth() : library::kMinWidth;
  const int max = GetMaxWidth();
  return std::max(std::min(library::kMinWidth, max), std::min(preferred, max));
}

void KoanLibraryController::LayoutWidget() {
  if (!widget_) {
    return;
  }
  // The side is logical: in a right-to-left UI the sidebar is on the
  // screen's right unless it is "on the right" (like KoanToast).
  const bool on_right = IsSidebarOnRight(browser_view_);
  on_screen_right_ = IsOnScreenRight();
  view_->SetSide(on_right, on_screen_right_);
  // While the width eases the widget keeps the width the resize needs: the
  // resize's steps don't come here (GetLibraryResizeWidgetWidth()).
  const int resize_width = resize_.is_animating() ? resize_widget_width_ : 0;
  // On the Mac with the Library on the screen's right it stays as wide as the
  // panel can be, so that a section switch doesn't move its window's origin
  // (GetLibraryWidgetWidth(), #733). Elsewhere the origin doesn't move, or the
  // window shows its frame and content together (Linux).
#if BUILDFLAG(IS_MAC)
  const int fixed_width = on_screen_right_ ? GetMaxWidth() : 0;
#else
  const int fixed_width = 0;
#endif
  widget_bounds_ = GetLibraryWidgetBounds(
      GetArea(), GetLibraryWidgetWidth(width_, resize_width, fixed_width),
      on_screen_right_);
  widget_->SetBounds(widget_bounds_);
  SetProgress(progress_);
}

void KoanLibraryController::SetEscapeRegistered(bool registered) {
  const ui::Accelerator escape(ui::VKEY_ESCAPE, ui::EF_NONE);
  if (registered && !escape_focus_manager_) {
    escape_focus_manager_ = browser_view_->GetFocusManager();
    if (escape_focus_manager_) {
      escape_focus_manager_->RegisterAccelerator(
          escape, ui::AcceleratorManager::kNormalPriority, this);
    }
  } else if (!registered && escape_focus_manager_) {
    escape_focus_manager_->UnregisterAccelerator(escape, this);
    escape_focus_manager_ = nullptr;
  }
}

std::unique_ptr<views::View> CreateLibraryButton(BrowserView* browser_view) {
  KoanBrowserViewController* controller =
      KoanBrowserViewController::From(browser_view);
  if (!controller || !controller->library()->IsAvailable()) {
    return nullptr;
  }
  return std::make_unique<KoanLibraryButton>(controller->library());
}

}  // namespace koan
