// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_AGENT_SCOPE_H_
#define KOAN_BROWSER_KOAN_AGENT_SCOPE_H_

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback_forward.h"
#include "base/functional/callback_helpers.h"

namespace content {
class DevToolsAgentHost;
class WebContents;
}  // namespace content

namespace extensions {
class Extension;
}  // namespace extensions

namespace sessions {
struct SessionWindow;
}  // namespace sessions

namespace koan {

// Which tabs an extension may drive with chrome.debugger (an agent, e.g.
// OpenCode Browse): the tabs it opened, the tabs those tabs opened, and the
// tabs the user lent it from the tab menu. The user's own tabs are refused,
// and a tab where the user stopped the agent stays refused until the user
// lends it again. Agent tabs that an extension opened and drove are not
// restored after a restart.
// The header alone is what upstream's hooks include (chrome.debugger,
// chrome.tabs.create, chrome.windows.create, session restore), so their
// targets need no Koan dependencies; the definitions link through the tab
// menu (koan_menus.cc) and the URL bar's commands (koan_shell_events.cc).
// Note: .agents/notes/features/agents.md

// chrome.tabs.create or chrome.windows.create opened `contents` for
// `extension`. The hooks pass `ExtensionFunction::extension()`, which is null
// when a WebUI page with no extension called the API: chrome://bookmarks
// opens its tabs through bookmarkManagerPrivate, which shares
// `OpenTabHelper::OpenTab()` with chrome.tabs.create, and chrome.windows.create
// allows WebUI callers. Such a tab is the user's, not an agent's. The hooks
// must not call `ExtensionFunction::extension_id()` for it: that dereferences
// the null extension (#829).
void OnExtensionOpenedTab(const extensions::Extension* extension,
                          content::WebContents* contents);

// Whether the extension `extension_id` may attach chrome.debugger to `host`.
// When not, `error` says why, for the agent to read.
bool MayExtensionDebug(std::string_view extension_id,
                       content::DevToolsAgentHost& host,
                       std::string* error);

// The extension's debugger client attached to `host`. `stop` detaches it as
// Chrome's debugging bar's Cancel does (the extension hears
// "canceled_by_user"). The client holds the returned runner until it goes.
[[nodiscard]] base::ScopedClosureRunner OnExtensionDebuggerAttached(
    std::string_view extension_id,
    content::DevToolsAgentHost& host,
    base::OnceClosure stop);

// Session restore: drops from `windows` the tabs an agent opened and drove,
// and the windows left with no tabs.
void DropAgentTabs(
    std::vector<std::unique_ptr<sessions::SessionWindow>>& windows);

// For the tab menu.

// An agent holds `contents`: a debugger client other than the user's own
// DevTools is attached, or an extension may attach to it.
bool IsHeldByAgent(content::WebContents* contents);

// Detaches every agent from `contents` and refuses them until the user lends
// it again.
void StopAgentsInTab(content::WebContents* contents);

// StopAgentsInTab() on every tab.
void StopAllAgents();

// Lets the extension `extension_id` drive `contents`, and tells it so by
// running its toolbar action on that tab (how OpenCode Browse takes a tab).
void LendTab(std::string_view extension_id, content::WebContents* contents);

// Extensions in `contents`' profile that can use chrome.debugger and have a
// toolbar action, as {id, name}, sorted by id.
struct AgentExtension {
  std::string id;
  std::u16string name;
};
std::vector<AgentExtension> GetAgentExtensions(content::WebContents* contents);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_AGENT_SCOPE_H_
