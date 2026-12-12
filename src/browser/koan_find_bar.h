// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_FIND_BAR_H_
#define KOAN_BROWSER_KOAN_FIND_BAR_H_

#include "ui/gfx/geometry/rect.h"

namespace koan {

// Where the find bar may go, in screen coordinates. Upstream Webium puts it
// under its URL bar, as wide as the bar; Koan's URL bar is in the sidebar, so
// that covered the tabs. Koan puts it over the page (top right, as Chrome).
gfx::Rect FindBarBoundingBox(const gfx::Rect& location_bar,
                             const gfx::Rect& contents);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_FIND_BAR_H_
