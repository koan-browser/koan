// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_frameless_frame_view.h"

#include "base/memory/raw_ptr.h"
#include "ui/base/hit_test.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"
#include "ui/views/window/client_view.h"
#include "ui/views/window/frame_view.h"

namespace koan {

namespace {

// How far in from the window's edge a press resizes it, and how long the
// corners that resize both ways are.
constexpr int kResizeBorder = 6;
constexpr int kResizeCorner = 16;

class FramelessFrameView : public views::FrameView {
 public:
  explicit FramelessFrameView(views::Widget* widget) : widget_(widget) {}

  // views::FrameView:
  gfx::Rect GetBoundsForClientView() const override { return bounds(); }

  gfx::Rect GetWindowBoundsForClientBounds(
      const gfx::Rect& client_bounds) const override {
    return client_bounds;
  }

  int NonClientHitTest(const gfx::Point& point) override {
    if (!bounds().Contains(point)) {
      return HTNOWHERE;
    }
    if (!widget_->IsMaximized() && !widget_->IsFullscreen()) {
      const int edge = GetHTComponentForFrame(
          point, gfx::Insets(kResizeBorder), kResizeCorner, kResizeCorner,
          widget_->widget_delegate()->CanResize());
      if (edge != HTNOWHERE) {
        return edge;
      }
    }
    return widget_->client_view()->NonClientHitTest(point);
  }

 private:
  const raw_ptr<views::Widget> widget_;
};

}  // namespace

std::unique_ptr<views::FrameView> CreateFramelessFrameView(
    views::Widget* widget) {
  return std::make_unique<FramelessFrameView>(widget);
}

}  // namespace koan
