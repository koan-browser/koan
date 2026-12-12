// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_MENUS_H_
#define KOAN_BROWSER_KOAN_MENUS_H_

#include <optional>

class BrowserWindowInterface;

namespace tabs {
class TabInterface;
}

namespace ui {
class SimpleMenuModel;
}

namespace koan {

// Koan's tabs are always in the vertical sidebar (the core keeps upstream's
// tab strip mode vertical, koan_shell_events.cc), so Chromium's menus lose
// their "Show tabs horizontally" switch.
// Note: .agents/notes/features/sidebar-tabs.md

// The tab right-click menu (TabMenuModel) for `tab`, once built. It also
// loses "Add tab to reading list": Koan has no reading list surface. It gains
// "Add to Essentials" / "Remove from Essentials" before Pin (pinned tiles,
// koan_pinned_tabs.h; .agents/notes/features/pinned-tabs.md).
void AdjustTabMenu(ui::SimpleMenuModel& menu, tabs::TabInterface* tab);

// Whether Koan's own item `command_id` of the tab menu is enabled for `tab`;
// nullopt when `command_id` isn't Koan's (the menu asks upstream then).
std::optional<bool> IsTabMenuCommandEnabled(tabs::TabInterface* tab,
                                            int command_id);

// Runs Koan's own item `command_id` of the tab menu on `tab` in `browser`.
// False when `command_id` isn't Koan's (the menu runs upstream's then).
bool ExecuteTabMenuCommand(BrowserWindowInterface* browser,
                           tabs::TabInterface* tab,
                           int command_id);

// The app menu (AppMenuModel), once built: the switch is in "More tools";
// "Bookmarks and lists" loses the bookmarks bar and Chromium's bookmarks side
// panel, and its import item a label too wide for the submenu's width cap.
void AdjustAppMenu(ui::SimpleMenuModel& menu);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_MENUS_H_
