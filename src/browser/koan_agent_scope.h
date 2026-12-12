// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_AGENT_SCOPE_H_
#define KOAN_BROWSER_KOAN_AGENT_SCOPE_H_

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback_forward.h"
#include "base/functional/callback_helpers.h"

class BrowserWindowInterface;

class PrefRegistrySimple;

namespace content {
class BrowserContext;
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
// lends it again. A lend is one visible session: the extension must attach
// within 60 seconds while the tab stays on the lent origin, and the session
// then lasts while it has a client that shows the agent dot, on any site.
// Agent tabs that an extension opened and drove are not restored after a
// restart, unless the user stopped the agent in them. A discard keeps the
// opener's ownership and ends a lend. Rules: koan_agent_grant.h.
// The header alone is what upstream's hooks include (chrome.debugger,
// chrome.tabs.create, chrome.windows.create, session restore, the profile's
// prefs), so their targets need no Koan dependencies; the definitions link
// through the tab menu (koan_menus.cc) and the URL bar's commands
// (koan_shell_events.cc). Note: .agents/notes/features/agents.md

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
// it again. The tab is the user's from then on, for restore too.
void StopAgentsInTab(content::WebContents* contents);

// Whether "Stop all agents" has anything to stop: a tab has a grant (a lend,
// used or not, or an opener's ownership), or a client other than the user's
// own DevTools window (an extension's or a remote one) is on a tab.
bool AnyAgentsToStop();

// StopAgentsInTab() on every tab, then pauses (disables) the agent
// extensions (chrome.debugger) that held a tab or had a client on one, so
// none opens new tabs at once. Other extensions lose their tabs' grants but
// stay on. "Resume agents" turns the paused ones back on. The user ran it in
// `window`: AddAgentsStoppedCallback()'s callbacks hear it, with how many
// extensions it paused.
void StopAllAgents(BrowserWindowInterface* window);
base::CallbackListSubscription AddAgentsStoppedCallback(
    base::RepeatingCallback<void(BrowserWindowInterface* window, int paused)>
        callback);

// Whether an extension "Stop all agents" paused is still installed and off
// for that reason, in a profile with a window ("Resume agents" is offered).
bool HasPausedAgents();

// Turns on again exactly the extensions "Stop all agents" paused, and
// forgets them. One the user turned on or removed since is not in the list.
void ResumeAgents();

// Keeps the paused list in step with chrome://extensions for `context`'s
// profile from now on (each window calls it).
void WatchPausedAgents(content::BrowserContext* context);

// Called from the profile's RegisterProfilePrefs(): the paused list.
void RegisterAgentScopePrefs(PrefRegistrySimple* registry);

// Lets the extension `extension_id` drive `contents`, and tells it so by
// running its toolbar action on that tab (how OpenCode Browse takes a tab).
// The extension must attach to the tab's page within 60 seconds, before the
// tab goes to another origin; the lend then lasts while it has a client that
// shows the agent dot, and ends on stop.
void LendTab(std::string_view extension_id, content::WebContents* contents);

// Agent extensions (chrome.debugger) in `contents`' profile that have a
// toolbar action, as {id, name}, sorted by id.
struct AgentExtension {
  std::string id;
  std::u16string name;
};
std::vector<AgentExtension> GetAgentExtensions(content::WebContents* contents);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_AGENT_SCOPE_H_
