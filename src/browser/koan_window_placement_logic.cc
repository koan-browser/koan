// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_window_placement_logic.h"

#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/vector2d.h"

namespace koan {

std::optional<gfx::Rect> BoundsOnVisibleScreen(
    const gfx::Rect& window,
    base::span<const gfx::Rect> work_areas,
    const gfx::Rect& fallback) {
  if (work_areas.empty() || window.IsEmpty()) {
    return std::nullopt;
  }
  const gfx::Rect* best = nullptr;
  const gfx::Rect* first_non_empty = nullptr;
  int best_area = 0;
  for (const gfx::Rect& area : work_areas) {
    if (area.IsEmpty()) {
      continue;
    }
    if (!first_non_empty) {
      first_non_empty = &area;
    }
    if (area.Contains(window)) {
      return std::nullopt;
    }
    const gfx::Rect shown = gfx::IntersectRects(area, window);
    const int shown_area = shown.width() * shown.height();
    if (shown_area > best_area) {
      best_area = shown_area;
      best = &area;
    }
  }
  if (best) {
    gfx::Rect fitted = window;
    fitted.AdjustToFit(*best);
    return fitted;
  }
  const gfx::Rect target =
      !fallback.IsEmpty() ? fallback
                          : (first_non_empty ? *first_non_empty : gfx::Rect());
  if (target.IsEmpty()) {
    return std::nullopt;
  }
  gfx::Size size = window.size();
  size.SetToMin(target.size());
  return gfx::Rect(
      target.CenterPoint() - gfx::Vector2d(size.width() / 2, size.height() / 2),
      size);
}

}  // namespace koan
