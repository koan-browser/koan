// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_SIDEBAR_PREFS_H_
#define KOAN_BROWSER_KOAN_SIDEBAR_PREFS_H_

#include "koan/browser/koan_sidebar_prefs_logic.h"

class PrefRegistrySimple;

// Profile prefs for the shell's sidebar placement and width. Registered in the
// profile's RegisterProfilePrefs() (the header alone is what upstream's hooks
// include); read/written by ShellEventsHandler and chrome://settings.
namespace koan {

// Whether the sidebar sits on the right side of the window instead of the left.
inline constexpr char kSidebarOnRightPref[] = "koan.sidebar.on_right";

// Custom sidebar width in CSS pixels (0 means responsive default).
inline constexpr char kSidebarWidthPref[] = "koan.sidebar.width";

void RegisterSidebarPrefs(PrefRegistrySimple* registry);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SIDEBAR_PREFS_H_
