// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_menus.h"

#include <optional>

#include "base/strings/strcat.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"
#include "koan/browser/koan_agent_scope.h"
#include "koan/browser/koan_pinned_tabs.h"
#include "ui/menus/simple_menu_model.h"

namespace koan {

namespace {

// Koan's tab menu items, clear of upstream's ContextMenuCommand values and
// of extensions' custom ids.
constexpr int kToggleTileCommand = 0x4B0A0;
constexpr int kStopAgentCommand = 0x4B0A1;
constexpr int kStopAllAgentsCommand = 0x4B0A2;
constexpr int kResumeAgentsCommand = 0x4B0A3;
// "Let <extension> use this tab", one per agent extension
// (GetAgentExtensions), at most kMaxLendCommands.
constexpr int kLendCommandBase = 0x4B0B0;
constexpr int kMaxLendCommands = 8;

content::WebContents* ContentsOf(tabs::TabInterface* tab) {
  return tab ? tab->GetContents() : nullptr;
}

// The agent items, at the end: stop the agent in this tab, or lend it to
// one; stop every agent while any holds a tab or is attached anywhere; turn
// back on the agents "Stop all agents" paused
// (.agents/notes/features/agents.md).
void AddAgentItems(ui::SimpleMenuModel& menu, tabs::TabInterface* tab) {
  content::WebContents* contents = ContentsOf(tab);
  if (!contents) {
    return;
  }
  const size_t before = menu.GetItemCount();
  // TODO(koan): localize with the rest of Koan's strings.
  if (IsHeldByAgent(contents)) {
    menu.AddItem(kStopAgentCommand, u"Stop agent in this tab");
  } else {
    std::vector<AgentExtension> agents = GetAgentExtensions(contents);
    for (int i = 0; i < static_cast<int>(agents.size()) && i < kMaxLendCommands;
         ++i) {
      menu.AddItem(kLendCommandBase + i,
                   base::StrCat({u"Let ", agents[i].name, u" use this tab"}));
    }
  }
  if (AnyAgentsToStop()) {
    menu.AddItem(kStopAllAgentsCommand, u"Stop all agents");
  }
  if (HasPausedAgents()) {
    menu.AddItem(kResumeAgentsCommand, u"Resume agents");
  }
  if (menu.GetItemCount() > before && before > 0 &&
      menu.GetTypeAt(before - 1) != ui::MenuModel::TYPE_SEPARATOR) {
    menu.InsertSeparatorAt(before, ui::NORMAL_SEPARATOR);
  }
}

bool IsAgentCommand(int command_id) {
  return command_id == kStopAgentCommand ||
         command_id == kStopAllAgentsCommand ||
         command_id == kResumeAgentsCommand ||
         (command_id >= kLendCommandBase &&
          command_id < kLendCommandBase + kMaxLendCommands);
}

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

void AdjustTabMenu(ui::SimpleMenuModel& menu, tabs::TabInterface* tab) {
  RemoveCommand(menu, TabStripModel::CommandToggleVertical);
  RemoveCommand(menu, TabStripModel::CommandAddToReadLater);
  std::optional<size_t> pin =
      menu.GetIndexOfCommandId(TabStripModel::CommandTogglePinned);
  if (tab && pin) {
    // TODO(koan): localize with the rest of Koan's strings.
    menu.InsertItemAt(
        *pin, kToggleTileCommand,
        IsPinnedTile(tab) ? u"Remove from Essentials" : u"Add to Essentials");
  }
  AddAgentItems(menu, tab);
}

std::optional<bool> IsTabMenuCommandEnabled(tabs::TabInterface* tab,
                                            int command_id) {
  if (IsAgentCommand(command_id)) {
    return true;
  }
  if (command_id != kToggleTileCommand) {
    return std::nullopt;
  }
  return IsPinnedTile(tab) || CanBePinnedTile(tab);
}

bool ExecuteTabMenuCommand(BrowserWindowInterface* browser,
                           tabs::TabInterface* tab,
                           int command_id) {
  if (command_id == kStopAgentCommand) {
    StopAgentsInTab(ContentsOf(tab));
    return true;
  }
  if (command_id == kStopAllAgentsCommand) {
    StopAllAgents(browser);
    return true;
  }
  if (command_id == kResumeAgentsCommand) {
    ResumeAgents();
    return true;
  }
  if (IsAgentCommand(command_id)) {
    std::vector<AgentExtension> agents = GetAgentExtensions(ContentsOf(tab));
    const size_t index = static_cast<size_t>(command_id - kLendCommandBase);
    if (index < agents.size()) {
      LendTab(agents[index].id, ContentsOf(tab));
    }
    return true;
  }
  if (command_id != kToggleTileCommand) {
    return false;
  }
  // In: the last tile. Out: the first pinned row.
  const bool tile = !IsPinnedTile(tab);
  PlacePinnedTab(browser, tab, tile, tile ? kMaxPinnedTiles : 0);
  return true;
}

void AdjustAppMenu(ui::SimpleMenuModel& menu) {
  // "Bookmarks and lists" (a BookmarkSubMenuModel, a SimpleMenuModel, built in
  // its constructor): Koan has no bookmarks bar and no Chromium bookmarks side
  // panel (the sidebar has its own panel). AppMenu caps this submenu at 400
  // DIP (BookmarkMenuDelegate's kMaxMenuWidth), and with the shortcut column
  // the longest labels were cut off ("Show bookmarks in side p...",
  // "Import bookmarks and se..."); the import item takes the shorter name the
  // URL bar's command uses. English, like Koan's other menu strings.
  ui::MenuModel* bookmarks = &menu;
  size_t manager_index = 0;
  if (ui::MenuModel::GetModelAndIndexForCommandId(IDC_SHOW_BOOKMARK_MANAGER,
                                                  &bookmarks, &manager_index) &&
      bookmarks != &menu) {
    auto& submenu = static_cast<ui::SimpleMenuModel&>(*bookmarks);
    RemoveCommand(submenu, IDC_SHOW_BOOKMARK_BAR);
    RemoveCommand(submenu, IDC_BOOKMARK_BAR_SUBMENU);
    RemoveCommand(submenu, IDC_SHOW_BOOKMARK_SIDE_PANEL);
    if (std::optional<size_t> import =
            submenu.GetIndexOfCommandId(IDC_IMPORT_SETTINGS)) {
      // TODO(koan): localize with the rest of Koan's strings.
      submenu.SetLabel(*import, u"Import browser data\u2026");
    }
  }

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
