// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// The badge of --koan-shell-source (koan_shell_source.h): a native child
// widget in a shell window's bottom-right corner. Chromium's bad-flags infobar
// can't carry it: the Webium window has no infobar container. The window
// title alone isn't seen (the shell draws the whole window, and on Linux there
// is no title bar). The shell page can't carry it either: the folder's own
// code is that page.

#include <algorithm>
#include <memory>
#include <optional>
#include <string>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "build/build_config.h"
#include "content/public/browser/web_contents.h"
#include "koan/browser/koan_shell_source.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/label.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace koan {

namespace {

// Distance from the window's right and bottom edges; the widest the badge
// gets (a long folder path is elided in the middle; a refusal wraps to at
// most kMaxLines lines); the narrowest (so a tiny window can't shrink it away).
constexpr int kMarginRight = 24;
constexpr int kMarginBottom = 10;
constexpr int kMaxWidth = 460;
constexpr int kMinWidth = 48;
constexpr size_t kMaxLines = 3;
// The shell's sidebar (--koan-sidebar-width, 248 px in shell/src/motion.css)
// plus a gap: the badge stays right of it in a narrow window, so it doesn't
// cover the sidebar's footer, until it would get narrower than kMinWidth.
constexpr int kSidebarClearance = 260;

class ShellSourceBadge : public views::WidgetObserver {
 public:
  ShellSourceBadge(views::Widget* window, content::WebContents* web_contents)
      : window_(window), web_contents_(web_contents->GetWeakPtr()) {
    badge_ = std::make_unique<views::Widget>();
    views::Widget::InitParams params(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET,
        views::Widget::InitParams::TYPE_CONTROL);
    params.name = "KoanShellSourceBadge";
    params.parent = window->GetNativeView();
    params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
    // As the find bar: never takes activation from the browser window.
    params.activatable = views::Widget::InitParams::Activatable::kNo;
    // The pointer goes through to the page under it: the badge only shows.
    params.accept_events = false;
    badge_->Init(std::move(params));

    auto label = std::make_unique<views::Label>();
    label->SetAutoColorReadabilityEnabled(false);
    label->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(4, 10)));
    label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    label_ = badge_->SetContentsView(std::move(label));

    observation_.Observe(window);
    subscription_ = AddShellSourceStateCallback(
        web_contents,
        base::BindRepeating(&ShellSourceBadge::Update, base::Unretained(this)));
    Update();
    badge_->ShowInactive();
  }

  ShellSourceBadge(const ShellSourceBadge&) = delete;
  ShellSourceBadge& operator=(const ShellSourceBadge&) = delete;
  ~ShellSourceBadge() override = default;

  // views::WidgetObserver:
  void OnWidgetBoundsChanged(views::Widget* window,
                             const gfx::Rect& new_bounds) override {
    // A move needs nothing: the badge's bounds are relative to the window.
    if (new_bounds.size() != window_size_) {
      Place();
    }
  }
  void OnWidgetDestroyed(views::Widget* window) override {
    // The window's native window took the badge's with it.
    observation_.Reset();
    window_ = nullptr;
    delete this;
  }

 private:
  void Update() {
    // Runs only from the constructor and the page's own callback list, so
    // the page is alive; checked anyway.
    if (!web_contents_) {
      return;
    }
    const std::optional<ShellSourceState> state =
        GetShellSourceState(web_contents_.get());
    if (!state) {
      return;
    }
    std::u16string text;
    if (state->refusal) {
      // The reason says how to fix it (koan_shell_source_check.h).
      text =
          base::StrCat({state->refused_mid_load
                            ? u"Shell folder refused mid-load: "
                            : u"Shell folder refused, built-in shell shown: ",
                        base::UTF8ToUTF16(*state->refusal),
                        u". Fix it, then reload the shell."});
      // Multi-line labels elide only at the tail: set that first (Label
      // CHECKs the pair).
      label_->SetElideBehavior(gfx::ELIDE_TAIL);
      label_->SetMultiLine(true);
      label_->SetMaxLines(kMaxLines);
      label_->SetBackground(views::CreateRoundedRectBackground(
          SkColorSetRGB(0xB3, 0x26, 0x1E), 6.0f));
      label_->SetEnabledColor(SK_ColorWHITE);
    } else {
      text = base::StrCat(
          {u"Shell loaded from ", state->folder.LossyDisplayName()});
      label_->SetMultiLine(false);
      label_->SetMaxLines(0);
      label_->SetElideBehavior(gfx::ELIDE_MIDDLE);
      label_->SetBackground(views::CreateRoundedRectBackground(
          SkColorSetRGB(0xFF, 0xC1, 0x07), 6.0f));
      label_->SetEnabledColor(SK_ColorBLACK);
    }
    if (text == label_->GetText()) {
      return;
    }
    label_->SetText(text);
    label_->GetViewAccessibility().SetName(text);
    preferred_.reset();
    Place();
  }

  // Bottom right of the window. A child widget's bounds are relative to its
  // parent: on Aura to the parent's native window, whose client area is the
  // whole window (no title bar: KoanFramelessFrameView); on the Mac to the
  // window's frame origin (NativeWidgetMac::ConvertBoundsToScreenIfNeeded),
  // and Webium's NSWindow has a full-size content view, so the frame's size is
  // the one to measure from.
  void Place() {
#if BUILDFLAG(IS_MAC)
    window_size_ = window_->GetWindowBoundsInScreen().size();
#else
    window_size_ = window_->GetClientAreaBoundsInScreen().size();
#endif
    const gfx::Size area = window_size_;
    if (!preferred_) {
      preferred_ = label_->GetPreferredSize();
    }
    const int room = std::max(
        std::min(kMaxWidth, area.width() - kSidebarClearance - kMarginRight),
        kMinWidth);
    const int width = std::min(preferred_->width(), room);
    const int height = label_->GetMultiLine() ? label_->GetHeightForWidth(width)
                                              : preferred_->height();
    badge_->SetBounds(gfx::Rect(
        std::max(0, area.width() - width - kMarginRight),
        std::max(0, area.height() - height - kMarginBottom), width, height));
  }

  raw_ptr<views::Widget> window_;
  // The window's shell page, which may go before the window does.
  base::WeakPtr<content::WebContents> web_contents_;
  std::unique_ptr<views::Widget> badge_;
  raw_ptr<views::Label> label_ = nullptr;
  gfx::Size window_size_;
  // The label's preferred size, until its text changes.
  std::optional<gfx::Size> preferred_;
  base::ScopedObservation<views::Widget, views::WidgetObserver> observation_{
      this};
  base::CallbackListSubscription subscription_;
};

}  // namespace

void MaybeShowShellSourceBadge(views::Widget* window,
                               content::WebContents* web_contents) {
  if (!window || !web_contents || !GetShellSourceState(web_contents)) {
    return;
  }
  new ShellSourceBadge(window, web_contents);  // Deletes itself with `window`.
}

}  // namespace koan
