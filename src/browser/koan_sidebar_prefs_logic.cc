// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_sidebar_prefs_logic.h"

#include <algorithm>

namespace koan {

int ClampSidebarWidth(int width) {
  if (width <= 0) {
    return 0;
  }
  return std::clamp(width, kSidebarMinWidth, kSidebarMaxWidth);
}

}  // namespace koan
