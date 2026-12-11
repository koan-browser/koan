// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_SHELL_RECOVERY_H_
#define KOAN_BROWSER_KOAN_SHELL_RECOVERY_H_

#include <memory>

#include "base/functional/callback_forward.h"

namespace content {
class NavigationHandle;
class WebContents;
class WebUI;
class WebUIController;
struct OpenURLParams;
}  // namespace content

namespace koan {

// Reloads the shell in `shell_contents` when its renderer dies, so a crashed
// shell comes back instead of leaving a blank window. The shell is a view of
// the core's state (shell/AGENTS.md), so a reload restores the window. After
// a few crashes in a row each reload waits longer (up to a minute), so a
// shell that crashes on load doesn't spin, but it is never given up on. Also
// ends a tab drag in progress, whose drop target died with the shell. Safe to
// call more than once for the same WebContents.
void ReloadShellAfterCrash(content::WebContents* shell_contents);

// The shell's own document loading a chrome://webui-browser URL into itself
// (location.reload(), Ctrl+R in the shell's DevTools) reaches the window's
// WebContentsDelegate as an OpenURL, which Browser would carry out in the
// active tab. Loads it in the shell instead and returns `shell_contents`;
// returns nullptr for any other URL or disposition (Browser handles those).
content::WebContents* OpenShellURLInShell(
    content::WebContents* shell_contents,
    const content::OpenURLParams& params,
    base::OnceCallback<void(content::NavigationHandle&)>&
        navigation_handle_callback);

// chrome://webui-browser only works as a window's shell: its controller needs
// the window. Anywhere else (typed in a tab, a restored tab) this inert
// controller stands in, without chrome.send or Mojo, so the page is blank
// instead of the browser crashing.
std::unique_ptr<content::WebUIController> CreateInertShellController(
    content::WebUI* web_ui);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SHELL_RECOVERY_H_
