// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_ACCELERATORS_H_
#define KOAN_BROWSER_KOAN_ACCELERATORS_H_

#include <vector>

#include "chrome/browser/ui/accelerator_table.h"

class BrowserWindowInterface;

namespace content {
class WebContents;
}  // namespace content

namespace input {
struct NativeWebKeyboardEvent;
}  // namespace input

namespace ui {
class AcceleratorManager;
}  // namespace ui

namespace koan {

// Koan's keys: Zen's defaults where Koan has the feature, over Chromium's
// accelerator table. Returns `upstream` without the entries Koan takes over
// (a key Koan gives another job, a command Koan moves to Zen's key) and with
// Koan's added. The core's accelerator path runs these, so they work with the
// page or the shell focused, and a busy shell can't swallow them.
// Note: .agents/notes/features/shortcuts.md
std::vector<AcceleratorMapping> Accelerators(
    std::vector<AcceleratorMapping> upstream);

// A key the shell answers (Ctrl+T opens the URL bar for a new tab,
// Ctrl+Shift+B the bookmarks panel, Ctrl+Shift+C copies the URL and the shell
// confirms it, Ctrl+W closes the URL bar opened for a new tab instead of the
// tab behind it): tells the shell in `shell_contents` and returns true; false
// when `command_id` isn't one of those, no shell listens or (Ctrl+W) no such
// bar is open (Chromium then runs the command as usual).
bool RunShellAccelerator(content::WebContents* shell_contents, int command_id);

// Whether the page gets a browser key (`command_id`, from `event`) before the
// browser, as Chrome's BrowserView decides: yes when a tab's page has focus
// and the key isn't reserved (Ctrl+W, Ctrl+T, Ctrl+N, Ctrl+Tab, ...: Chrome's
// BrowserCommandController::IsReservedCommandOrKey()), so a site can claim
// Ctrl+S or Ctrl+F. Keys typed in the shell stay core-first, so a busy shell
// can't swallow them.
bool PageGetsKeyFirst(BrowserWindowInterface* browser,
                      int command_id,
                      const input::NativeWebKeyboardEvent& event);

// A key the page had first and didn't take (no preventDefault): runs its
// browser command through `accelerators`. Returns whether one ran.
bool HandleKeyPageLeft(const input::NativeWebKeyboardEvent& event,
                       ui::AcceleratorManager& accelerators);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_ACCELERATORS_H_
