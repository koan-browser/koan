// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_AGENT_TABS_H_
#define KOAN_BROWSER_KOAN_AGENT_TABS_H_

#include "base/callback_list.h"
#include "base/functional/callback_forward.h"

namespace content {
class WebContents;
}  // namespace content

namespace koan {

// Tabs an agent is driving. Agents reach a tab over the DevTools protocol:
// OpenCode Browse's extension through chrome.debugger, or any remote
// debugging client. So a tab counts as an agent's while a DevTools client
// other than the user's own DevTools window is attached to its page.
// Nothing here grants or refuses access; it is what the shell shows, and
// what keeps the window drawing so an agent can screenshot its tab while the
// window is minimized (ShellEventsHandler).
// Note: .agents/notes/features/agents.md
bool IsAgentTab(content::WebContents* contents);

// False while no DevTools client is attached to any page or tab, so a caller
// can skip asking about each of thousands of tabs.
bool AnyAgentTabs();

// Runs `callback` (later, on the UI thread) whenever a DevTools client
// attaches to or detaches from any page, so IsAgentTab() may have changed.
base::CallbackListSubscription AddAgentTabsChangedCallback(
    base::RepeatingClosure callback);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_AGENT_TABS_H_
