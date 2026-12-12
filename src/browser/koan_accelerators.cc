// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_accelerators.h"

#include <algorithm>
#include <map>
#include <utility>

#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/ui/browser_command_controller.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/input/native_web_keyboard_event.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "koan/browser/koan_menu_keys.h"
#include "koan/browser/koan_shell_events.h"
#include "koan/browser/koan_split_view.h"
#include "third_party/blink/public/common/input/web_input_event.h"
#include "ui/base/accelerators/accelerator_manager.h"
#include "ui/content_accelerators/accelerator_util.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"

namespace koan {

namespace {

constexpr int kAccel = ui::EF_PLATFORM_ACCELERATOR;  // Ctrl; Cmd on macOS.

// Zen's own keys (zen-keysets.inc.xhtml) and the Firefox keys Zen moves
// (browser-sets-inc-xhtml.patch), for the features Koan has. Each takes its
// key from whatever Chromium had there.
constexpr AcceleratorMapping kKoanKeys[] = {
    // Compact mode: upstream's vertical tab strip collapse.
    {ui::VKEY_S, kAccel, IDC_TOGGLE_VERTICAL_TABS_COLLAPSE},
    // Save Page, moved off Ctrl+S by Zen.
    {ui::VKEY_S, kAccel | ui::EF_ALT_DOWN | ui::EF_SHIFT_DOWN, IDC_SAVE_PAGE},
    // Copy the page's URL (Chrome: Inspect element, which moves to Zen's
    // inspector key below).
    {ui::VKEY_C, kAccel | ui::EF_SHIFT_DOWN, IDC_COPY_URL},
#if !BUILDFLAG(IS_MAC)
    // DevTools' element picker: Zen moves Firefox's inspector key from C to
    // L (devtools key-shortcuts-ftl.patch). macOS keeps Chrome's Cmd+Opt+C
    // (its menu key): Cmd+Opt+L is Chrome's Downloads there.
    {ui::VKEY_L, ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN,
     IDC_DEV_TOOLS_INSPECT},
#endif
    // Pin or unpin the active tab (Chrome: bookmark all tabs).
    {ui::VKEY_D, kAccel | ui::EF_SHIFT_DOWN, IDC_WINDOW_PIN_TAB},
    // The sidebar's bookmarks panel (owner's pick; Chrome: the bookmarks
    // bar, which Koan doesn't have). The shell answers it.
    {ui::VKEY_B, kAccel | ui::EF_SHIFT_DOWN, IDC_SHOW_BOOKMARK_SIDE_PANEL},
// Split view (koan_split_view.h): side by side, stacked, unsplit.
#if BUILDFLAG(IS_MAC)
    // Zen's Cmd+Opt+H/U are macOS's Hide Others and Chrome's View Source:
    // Aside's split keys (Cmd+Shift+\, Cmd+Shift+-) and Arc's close split
    // (Ctrl+Shift+-) instead.
    {ui::VKEY_OEM_5, ui::EF_COMMAND_DOWN | ui::EF_SHIFT_DOWN,
     kSplitSideBySideCommand},
    {ui::VKEY_OEM_MINUS, ui::EF_COMMAND_DOWN | ui::EF_SHIFT_DOWN,
     kSplitStackedCommand},
    {ui::VKEY_OEM_MINUS, ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN,
     kUnsplitCommand},
#else
    {ui::VKEY_V, ui::EF_CONTROL_DOWN | ui::EF_ALT_DOWN,
     kSplitSideBySideCommand},
    {ui::VKEY_H, ui::EF_CONTROL_DOWN | ui::EF_ALT_DOWN, kSplitStackedCommand},
    {ui::VKEY_U, ui::EF_CONTROL_DOWN | ui::EF_ALT_DOWN, kUnsplitCommand},
#endif
#if !BUILDFLAG(IS_MAC)
    // Quit: Firefox's Ctrl+Q (#838). Chromium binds no quit key on Linux (its
    // Ctrl+Q is Android's), so only the app menu's Exit quit.
    // IDC_EXIT is reserved: a page can't keep the key, and Webium drops its
    // key repeats. macOS keeps Cmd+Q in the menu bar (AppController).
    {ui::VKEY_Q, ui::EF_CONTROL_DOWN, IDC_EXIT},
#endif
};

// Commands whose upstream keys Koan drops, so each has only Zen's key.
constexpr int kMovedCommands[] = {
    IDC_TOGGLE_VERTICAL_TABS_COLLAPSE,
    IDC_SAVE_PAGE,
    IDC_SHOW_BOOKMARK_SIDE_PANEL,
#if !BUILDFLAG(IS_MAC)
    IDC_DEV_TOOLS_INSPECT,
#endif
};

bool SameKey(const AcceleratorMapping& a, const AcceleratorMapping& b) {
  return a.keycode == b.keycode && a.modifiers == b.modifiers;
}

}  // namespace

std::vector<AcceleratorMapping> Accelerators(
    std::vector<AcceleratorMapping> upstream) {
  std::erase_if(upstream, [](const AcceleratorMapping& entry) {
    return std::ranges::contains(kMovedCommands, entry.command_id) ||
           std::ranges::any_of(kKoanKeys, [&](const AcceleratorMapping& koan) {
             return SameKey(koan, entry);
           });
  });
  upstream.insert(upstream.end(), std::begin(kKoanKeys), std::end(kKoanKeys));
  return upstream;
}

void ApplyKoanMenuKeys(std::map<int, ui::Accelerator>& menu_keys) {
  std::vector<AcceleratorMapping> table;
  for (const auto& [command_id, key] : menu_keys) {
    table.push_back({key.key_code(), key.modifiers(), command_id});
  }
  menu_keys.clear();
  // Koan's keys come last, so they win for a command that has two.
  for (const AcceleratorMapping& entry : Accelerators(std::move(table))) {
    menu_keys.insert_or_assign(entry.command_id,
                               ui::Accelerator(entry.keycode, entry.modifiers));
  }
}

bool RunShellAccelerator(content::WebContents* shell_contents, int command_id) {
  switch (command_id) {
    case IDC_NEW_TAB:
      return OpenUrlBarForNewTab(shell_contents);
    case IDC_CLOSE_TAB:
      return CloseNewTabBar(shell_contents);
    case IDC_SHOW_BOOKMARK_SIDE_PANEL:
      return ToggleBookmarksPanel(shell_contents);
    case IDC_COPY_URL:
      return CopyUrl(shell_contents);
    case kSplitSideBySideCommand:
    case kSplitStackedCommand:
    case kUnsplitCommand:
      return RunSplitCommand(shell_contents, command_id);
    default:
      return false;
  }
}

bool PageGetsKeyFirst(BrowserWindowInterface* browser,
                      int command_id,
                      const input::NativeWebKeyboardEvent& event) {
  tabs::TabInterface* tab = browser->GetActiveTabInterface();
  if (!tab || !tab->GetContents() ||
      !tab->GetContents()->ContainsOrIsFocusedWebContents()) {
    return false;
  }
  auto* controller = chrome::BrowserCommandController::From(browser);
  return controller && !controller->IsReservedCommandOrKey(command_id, event);
}

bool HandleKeyPageLeft(const input::NativeWebKeyboardEvent& event,
                       ui::AcceleratorManager& accelerators) {
  // As views::UnhandledKeyboardEventHandler: DevTools marks its synthetic
  // keys to skip the browser, and accelerators fire on key down.
  if (event.skip_if_unhandled ||
      event.GetType() != blink::WebInputEvent::Type::kRawKeyDown) {
    return false;
  }
  return accelerators.Process(
      ui::GetAcceleratorFromNativeWebKeyboardEvent(event));
}

}  // namespace koan
