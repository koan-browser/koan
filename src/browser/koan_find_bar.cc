// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_find_bar.h"

namespace koan {

gfx::Rect FindBarBoundingBox(const gfx::Rect& location_bar,
                             const gfx::Rect& contents) {
  return contents;
}

}  // namespace koan
