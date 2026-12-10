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
#include "base/scoped_observation.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "koan/browser/koan_shell_source.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/label.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace koan {

namespace {

// Distance from the window's right and bottom edges, and the widest the badge
// gets (a long folder path is elided in the middle; the tooltip has it all).
constexpr int kMarginRight = 24;
constexpr int kMarginBottom = 10;
constexpr int kMaxWidth = 460;

class ShellSourceBadge : public views::WidgetObserver {
 public:
  explicit ShellSourceBadge(views::Widget* window) : window_(window) {
    badge_ = std::make_unique<views::Widget>();
    views::Widget::InitParams params(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET,
        views::Widget::InitParams::TYPE_CONTROL);
    params.name = "KoanShellSourceBadge";
    params.parent = window->GetNativeView();
    params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
    // As the find bar: never takes activation from the browser window.
    params.activatable = views::Widget::InitParams::Activatable::kNo;
    badge_->Init(std::move(params));

    auto label = std::make_unique<views::Label>();
    label->SetAutoColorReadabilityEnabled(false);
    label->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(4, 10)));
    label->SetElideBehavior(gfx::ELIDE_MIDDLE);
    label_ = badge_->SetContentsView(std::move(label));

    observation_.Observe(window);
    subscription_ = AddShellSourceStateCallback(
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
    Place();
  }
  void OnWidgetDestroyed(views::Widget* window) override {
    // The window's native window took the badge's with it.
    observation_.Reset();
    window_ = nullptr;
    delete this;
  }

 private:
  void Update() {
    const std::optional<ShellSourceState> state = GetShellSourceState();
    if (!state) {
      return;
    }
    const std::u16string folder = state->folder.LossyDisplayName();
    std::u16string text;
    std::u16string tooltip;
    if (state->refusal) {
      const std::u16string why = base::UTF8ToUTF16(*state->refusal);
      text = base::StrCat({u"Shell folder refused: ", why});
      tooltip = base::StrCat(
          {u"--koan-shell-source=", folder, u" was refused: ", why,
           u". Koan serves its built-in shell. Fix it and restart Koan."});
      label_->SetBackground(views::CreateRoundedRectBackground(
          SkColorSetRGB(0xB3, 0x26, 0x1E), 6.0f));
      label_->SetEnabledColor(SK_ColorWHITE);
    } else {
      text = base::StrCat({u"Shell loaded from ", folder});
      tooltip = base::StrCat(
          {u"This window's shell (sidebar, tabs, URL bar) runs code from ",
           folder,
           u", because Koan was started with --koan-shell-source. "
           u"Remove the switch to use the built-in shell."});
      label_->SetBackground(views::CreateRoundedRectBackground(
          SkColorSetRGB(0xFF, 0xC1, 0x07), 6.0f));
      label_->SetEnabledColor(SK_ColorBLACK);
    }
    label_->SetText(text);
    label_->SetCustomTooltipText(tooltip);
    label_->GetViewAccessibility().SetName(tooltip);
    Place();
  }

  // Bottom right of the window, in its client area's coordinates.
  void Place() {
    const gfx::Size area = window_->GetClientAreaBoundsInScreen().size();
    const gfx::Size preferred = label_->GetPreferredSize();
    const int width = std::max(0, std::min({preferred.width(), kMaxWidth,
                                            area.width() - 2 * kMarginRight}));
    const int height = preferred.height();
    badge_->SetBounds(gfx::Rect(
        std::max(0, area.width() - width - kMarginRight),
        std::max(0, area.height() - height - kMarginBottom), width, height));
  }

  raw_ptr<views::Widget> window_;
  std::unique_ptr<views::Widget> badge_;
  raw_ptr<views::Label> label_ = nullptr;
  base::ScopedObservation<views::Widget, views::WidgetObserver> observation_{
      this};
  base::CallbackListSubscription subscription_;
};

}  // namespace

void MaybeShowShellSourceBadge(views::Widget* window) {
  if (!window || !GetShellSourceState()) {
    return;
  }
  new ShellSourceBadge(window);  // Deletes itself with `window`.
}

}  // namespace koan
