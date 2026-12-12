// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_AGENT_TABS_H_
#define KOAN_BROWSER_KOAN_AGENT_TABS_H_

#include <set>

#include "base/callback_list.h"
#include "base/functional/callback_forward.h"
#include "base/functional/callback_helpers.h"

namespace content {
class DevToolsAgentHost;
class WebContents;
}  // namespace content

namespace koan {

// Tabs an agent is driving. Agents reach a tab over the DevTools protocol:
// OpenCode Browse's extension through chrome.debugger, or any remote
// debugging client. So a tab counts as an agent's while an agent client (not
// the user's own DevTools window) is attached to its page or tab host — even
// if the user's own DevTools is also open on that tab. The user's DevTools
// alone never counts.
// Nothing here grants or refuses access; it is what the shell shows, and
// what keeps the window drawing so an agent can screenshot its tab while the
// window is minimized (ShellEventsHandler).
// Note: .agents/notes/features/agents.md
bool IsAgentTab(content::WebContents* contents);

// Whether a client attached to `host` shows the agent dot on `contents`:
// `host` is the tab's page host or tab host (not a subframe or worker).
// Shared with koan_agent_scope.cc so the lend's "live while the dot shows"
// rule and IsAgentTab() always agree.
bool IsAgentDotHost(content::WebContents* contents,
                    content::DevToolsAgentHost& host);

// Tracks an attached extension debugger client on a dot host so IsAgentTab()
// keeps showing the dot even when the user's own DevTools is also open on the
// tab, and notifies observers when the client attaches or detaches.
[[nodiscard]] base::ScopedClosureRunner TrackExtensionAgentClient(
    content::DevToolsAgentHost& host);

// False while no DevTools client is attached to any page or tab, so a caller
// can skip asking about each of thousands of tabs.
bool AnyAgentTabs();

// WebContents currently driven by an agent (for which IsAgentTab() is true).
// Walks only attached DevTools hosts (O(attached_hosts)), not every open tab.
std::set<content::WebContents*> GetAgentWebContents();

// Runs `callback` (later, on the UI thread) whenever a DevTools client
// attaches to or detaches from any page, so IsAgentTab() may have changed.
base::CallbackListSubscription AddAgentTabsChangedCallback(
    base::RepeatingClosure callback);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_AGENT_TABS_H_
