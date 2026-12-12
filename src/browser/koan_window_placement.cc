// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_window_placement.h"

#include <optional>
#include <vector>

#include "koan/browser/koan_window_placement_logic.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/widget/widget.h"

namespace koan {

void MoveOntoVisibleScreen(views::Widget* widget) {
  if (!widget) {
    return;
  }
  display::Screen* screen = display::Screen::Get();
  if (!screen) {
    return;
  }
  std::vector<gfx::Rect> work_areas;
  for (const display::Display& display : screen->GetAllDisplays()) {
    work_areas.push_back(display.work_area());
  }
  const std::optional<gfx::Rect> bounds =
      BoundsOnVisibleScreen(widget->GetWindowBoundsInScreen(), work_areas,
                            screen->GetPrimaryDisplay().work_area());
  if (bounds) {
    widget->SetBounds(*bounds);
  }
}

}  // namespace koan
