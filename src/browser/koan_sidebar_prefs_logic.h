// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_SIDEBAR_PREFS_LOGIC_H_
#define KOAN_BROWSER_KOAN_SIDEBAR_PREFS_LOGIC_H_

namespace koan {

// Bounds for the user-resized sidebar width, in CSS pixels. The lower bound
// matches motion.css (--koan-sidebar-min-width) and leaves room for the
// traffic-lights inset plus header navigation controls.
inline constexpr int kSidebarMinWidth = 212;
inline constexpr int kSidebarMaxWidth = 480;

// Clamps a stored or requested sidebar width. Any non-positive value means
// "use the responsive default width" (0). Positive values are clamped into
// [kSidebarMinWidth, kSidebarMaxWidth].
int ClampSidebarWidth(int width);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SIDEBAR_PREFS_LOGIC_H_
