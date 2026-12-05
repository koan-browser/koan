// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_menus.h"

#include <optional>

#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "ui/menus/simple_menu_model.h"

namespace koan {

namespace {

// Removes `command_id`, and the separator before it when that would leave two
// separators in a row (or one at the end).
void RemoveCommand(ui::SimpleMenuModel& menu, int command_id) {
  std::optional<size_t> index = menu.GetIndexOfCommandId(command_id);
  if (!index) {
    return;
  }
  menu.RemoveItemAt(*index);
  if (*index == 0 ||
      menu.GetTypeAt(*index - 1) != ui::MenuModel::TYPE_SEPARATOR) {
    return;
  }
  if (*index == menu.GetItemCount() ||
      menu.GetTypeAt(*index) == ui::MenuModel::TYPE_SEPARATOR) {
    menu.RemoveItemAt(*index - 1);
  }
}

}  // namespace

void AdjustTabMenu(ui::SimpleMenuModel& menu) {
  RemoveCommand(menu, TabStripModel::CommandToggleVertical);
  RemoveCommand(menu, TabStripModel::CommandAddToReadLater);
}

void AdjustAppMenu(ui::SimpleMenuModel& menu) {
  std::optional<size_t> index = menu.GetIndexOfCommandId(IDC_MORE_TOOLS_MENU);
  if (!index) {
    return;
  }
  // AppMenuModel builds "More tools" as a ToolsMenuModel, a SimpleMenuModel.
  ui::MenuModel* tools = menu.GetSubmenuModelAt(*index);
  if (tools) {
    RemoveCommand(static_cast<ui::SimpleMenuModel&>(*tools),
                  IDC_TOGGLE_VERTICAL_TABS);
  }
}

}  // namespace koan
