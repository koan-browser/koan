// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_WINDOW_PLACEMENT_LOGIC_H_
#define KOAN_BROWSER_KOAN_WINDOW_PLACEMENT_LOGIC_H_

#include <optional>

#include "base/containers/span.h"
#include "ui/gfx/geometry/rect.h"

namespace koan {

// Where a window at `window` (screen coordinates) has to go for the user to
// see all of it, given the work areas of the screens shown now:
// - std::nullopt when one work area already holds the whole window, when
//   `window` is empty, or when every work area and `fallback` are empty
//   (nothing valid to move it to);
// - otherwise the window fitted into the work area that shows most of it
//   (moved, and shrunk only if it is larger than that area);
// - when no work area shows any of it, the window centred on `fallback` (the
//   main screen's work area), shrunk to fit it.
std::optional<gfx::Rect> BoundsOnVisibleScreen(
    const gfx::Rect& window,
    base::span<const gfx::Rect> work_areas,
    const gfx::Rect& fallback);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_WINDOW_PLACEMENT_LOGIC_H_
