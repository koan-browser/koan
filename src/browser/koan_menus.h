// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_MENUS_H_
#define KOAN_BROWSER_KOAN_MENUS_H_

namespace ui {
class SimpleMenuModel;
}

namespace koan {

// Koan's tabs are always in the vertical sidebar (the core keeps upstream's
// tab strip mode vertical, koan_shell_events.cc), so Chromium's menus lose
// their "Show tabs horizontally" switch.
// Note: .agents/notes/features/sidebar-tabs.md

// The tab right-click menu (TabMenuModel), once built. It also loses "Add tab
// to reading list": Koan has no reading list surface.
void AdjustTabMenu(ui::SimpleMenuModel& menu);

// The app menu (AppMenuModel), once built: the switch is in "More tools".
void AdjustAppMenu(ui::SimpleMenuModel& menu);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_MENUS_H_
