// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_browser_view_hooks.h"

#include <algorithm>

#include "chrome/browser/ui/views/frame/browser_view.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_compact_mode_controller.h"
#include "koan/browser/ui/views/koan_download_animation.h"
#include "koan/browser/ui/views/koan_quick_window_controller.h"
#include "koan/browser/ui/views/koan_split_header.h"
#include "koan/browser/ui/views/koan_welcome.h"
#include "koan/browser/ui/views/koan_window_glass.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/geometry/point.h"
#include "ui/views/view.h"

namespace koan {

void OnBrowserViewCreated(BrowserView* browser_view) {
  KoanBrowserViewController::CreateFor(browser_view);
  StartWindowGlass();
}

void OnBrowserViewDestroying(BrowserView* browser_view) {
  KoanBrowserViewController::DestroyFor(browser_view);
}

void OnSidebarDragCollapsed(BrowserView* browser_view) {
  if (auto* controller = KoanBrowserViewController::From(browser_view)) {
    controller->compact_mode()->OnSidebarDragCollapsed();
  }
}

bool ShowsDownloadAnimation(BrowserView* browser_view) {
  const KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  // With reduced motion neither animation runs.
  return controller && controller->download_animation()->IsEnabled() &&
         gfx::Animation::ShouldRenderRichAnimation();
}

bool IsWindowCoveredAt(BrowserView* browser_view, const gfx::Point& point) {
  const KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  if (!controller) {
    return false;
  }
  if (controller->welcome()->CoversPoint(point)) {
    return true;
  }
  // The split headers are child windows: on Linux the press on one is hit
  // tested here, in the frame, first.
  if (controller->split_header() && browser_view->parent()) {
    gfx::Point screen_point(point);
    views::View::ConvertPointToScreen(browser_view->parent(), &screen_point);
    return controller->split_header()->CoversScreenPoint(screen_point);
  }
  return false;
}

int ClientAreaTopForHitTest(int client_area_top) {
  return std::max(0, client_area_top);
}

bool IsWindowCaptionAt(BrowserView* browser_view, const gfx::Point& point) {
  const KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  return controller && controller->quick_window() &&
         controller->quick_window()->IsCaptionAt(point);
}

bool OwnsWindowTopRow(const BrowserView* browser_view) {
  return IsQuickWindow(browser_view);
}

}  // namespace koan
