// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_accelerators.h"

#include <algorithm>
#include <utility>

#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "koan/browser/koan_shell_events.h"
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
// DevTools' element picker: Zen moves Firefox's inspector key from C to
// L (devtools key-shortcuts-ftl.patch).
#if BUILDFLAG(IS_MAC)
    {ui::VKEY_L, ui::EF_COMMAND_DOWN | ui::EF_ALT_DOWN, IDC_DEV_TOOLS_INSPECT},
#else
    {ui::VKEY_L, ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN,
     IDC_DEV_TOOLS_INSPECT},
#endif
    // Pin or unpin the active tab (Chrome: bookmark all tabs).
    {ui::VKEY_D, kAccel | ui::EF_SHIFT_DOWN, IDC_WINDOW_PIN_TAB},
    // The sidebar's bookmarks panel (owner's pick; Chrome: the bookmarks
    // bar, which Koan doesn't have). The shell answers it.
    {ui::VKEY_B, kAccel | ui::EF_SHIFT_DOWN, IDC_SHOW_BOOKMARK_SIDE_PANEL},
};

// Commands whose upstream keys Koan drops, so each has only Zen's key.
constexpr int kMovedCommands[] = {
    IDC_TOGGLE_VERTICAL_TABS_COLLAPSE,
    IDC_SAVE_PAGE,
    IDC_SHOW_BOOKMARK_SIDE_PANEL,
    IDC_DEV_TOOLS_INSPECT,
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

bool RunShellAccelerator(content::WebContents* shell_contents, int command_id) {
  switch (command_id) {
    case IDC_NEW_TAB:
      return OpenUrlBarForNewTab(shell_contents);
    case IDC_SHOW_BOOKMARK_SIDE_PANEL:
      return ToggleBookmarksPanel(shell_contents);
    default:
      return false;
  }
}

}  // namespace koan
