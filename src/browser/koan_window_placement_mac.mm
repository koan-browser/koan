// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_window_placement.h"

#import <AppKit/AppKit.h>
#include <CoreGraphics/CoreGraphics.h>

#include <algorithm>
#include <array>
#include <optional>
#include <vector>

#include "base/containers/span.h"
#include "koan/browser/koan_window_placement_logic.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/mac/coordinate_conversion.h"
#include "ui/views/widget/widget.h"

namespace koan {

namespace {

// Filters NSScreen.screens to displays reported by CGGetActiveDisplayList.
// ScreenMac builds its display list from CGGetOnlineDisplayList and
// NSScreen.screens (which intentionally includes sleeping/inactive displays).
// Hypothesis for #864 (unconfirmed until tested on a Mac after unplugging an
// external monitor): if macOS kept an inactive or sleeping display in
// NSScreen.screens, filtering by CGGetActiveDisplayList excludes it so the
// picker moves onto an active display. This does not cover a virtual or
// phantom display that macOS still reports as active in
// CGGetActiveDisplayList. If no screen is active (every display asleep),
// falls back to all of NSScreen.screens.
NSArray<NSScreen*>* ShownScreens() {
  constexpr uint32_t kMaxDisplays = 32;
  std::array<CGDirectDisplayID, kMaxDisplays> active;
  uint32_t count = 0;
  if (CGGetActiveDisplayList(kMaxDisplays, active.data(), &count) !=
      kCGErrorSuccess) {
    return NSScreen.screens;
  }
  const base::span<const CGDirectDisplayID> ids =
      base::span(active).first(std::min(count, kMaxDisplays));
  NSMutableArray<NSScreen*>* shown = [NSMutableArray array];
  for (NSScreen* screen in NSScreen.screens) {
    const CGDirectDisplayID screen_id =
        [screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
    if (std::ranges::find(ids, screen_id) != ids.end()) {
      [shown addObject:screen];
    }
  }
  return shown.count ? shown : NSScreen.screens;
}

}  // namespace

void MoveOntoVisibleScreen(views::Widget* widget) {
  if (!widget) {
    return;
  }
  NSArray<NSScreen*>* screens = ShownScreens();
  if (!screens.count) {
    return;
  }
  std::vector<gfx::Rect> work_areas;
  for (NSScreen* screen in screens) {
    work_areas.push_back(gfx::ScreenRectFromNSRect(screen.visibleFrame));
  }
  // The screen with the key window or, at start, the one with the menu bar,
  // if the window server shows it.
  NSScreen* main = NSScreen.mainScreen;
  if (!main || ![screens containsObject:main]) {
    main = screens.firstObject;
  }
  const std::optional<gfx::Rect> bounds =
      BoundsOnVisibleScreen(widget->GetWindowBoundsInScreen(), work_areas,
                            gfx::ScreenRectFromNSRect(main.visibleFrame));
  if (bounds) {
    widget->SetBounds(*bounds);
  }
}

}  // namespace koan
