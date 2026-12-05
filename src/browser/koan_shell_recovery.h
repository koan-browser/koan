// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_SHELL_RECOVERY_H_
#define KOAN_BROWSER_KOAN_SHELL_RECOVERY_H_

namespace content {
class WebContents;
}

namespace koan {

// Reloads the shell in `shell_contents` when its renderer dies, so a crashed
// shell comes back instead of leaving a blank window. The shell is a view of
// the core's state (shell/AGENTS.md), so a reload restores the window. Gives
// up after a few crashes in a row, so a shell that crashes on load doesn't
// spin. Safe to call more than once for the same WebContents.
void ReloadShellAfterCrash(content::WebContents* shell_contents);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SHELL_RECOVERY_H_
