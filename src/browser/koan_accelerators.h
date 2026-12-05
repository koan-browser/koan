// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_ACCELERATORS_H_
#define KOAN_BROWSER_KOAN_ACCELERATORS_H_

#include <vector>

#include "chrome/browser/ui/accelerator_table.h"

namespace content {
class WebContents;
}  // namespace content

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
// Ctrl+Shift+B the bookmarks panel): tells the shell in `shell_contents` and
// returns true; false when `command_id` isn't one of those or no shell
// listens (Chromium then runs the command as usual).
bool RunShellAccelerator(content::WebContents* shell_contents, int command_id);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_ACCELERATORS_H_
