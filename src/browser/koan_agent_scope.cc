// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_agent_scope.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/no_destructor.h"
#include "base/scoped_multi_source_observation.h"
#include "base/strings/utf_string_conversions.h"
#include "base/supports_user_data.h"
#include "base/task/sequenced_task_runner.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "chrome/browser/devtools/devtools_window.h"
#include "chrome/browser/extensions/extension_action_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/sessions/content/content_serialized_navigation_builder.h"
#include "components/sessions/content/content_serialized_navigation_driver.h"
#include "components/sessions/content/extended_info_handler.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/session_constants.h"
#include "components/sessions/core/session_types.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_details.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "extensions/browser/disable_reason.h"
#include "extensions/browser/extension_action_manager.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_registry_observer.h"
#include "extensions/common/extension.h"
#include "extensions/common/mojom/api_permission_id.mojom-shared.h"
#include "extensions/common/permissions/permissions_data.h"
#include "koan/browser/koan_agent_grant.h"
#include "koan/browser/koan_agent_tabs.h"
#include "url/origin.h"

namespace koan {

namespace {

// Saved with each navigation entry of a tab an agent opened and drove, so
// session restore can leave it out (DropAgentTabs).
constexpr char kAgentTabKey[] = "koan_agent_tab";

// The mark on an entry. Not cloned: a duplicate of the tab is the user's.
class AgentEntryMark : public base::SupportsUserData::Data {};

class AgentEntryInfoHandler : public sessions::ExtendedInfoHandler {
 public:
  std::string GetExtendedInfo(content::NavigationEntry* entry) const override {
    return entry->GetUserData(kAgentTabKey) ? "1" : std::string();
  }
  // A tab the user reopens (recently closed) comes back as the user's.
  void RestoreExtendedInfo(const std::string& info,
                           content::NavigationEntry* entry) override {}
};

void RegisterEntryHandler() {
  static bool registered = false;
  if (registered) {
    return;
  }
  registered = true;
  sessions::ContentSerializedNavigationDriver::GetInstance()
      ->RegisterExtendedInfoHandler(kAgentTabKey,
                                    std::make_unique<AgentEntryInfoHandler>());
}

// Adds the mark to entries [from, to) of `contents` (`mark`), or removes it
// from every entry, and tells the session about them again.
void SetMarks(content::WebContents* contents, bool mark, int from, int to) {
  content::NavigationController& controller = contents->GetController();
  from = mark ? std::max(from, 0) : 0;
  to = mark ? std::min(to, controller.GetEntryCount())
            : controller.GetEntryCount();
  for (int i = from; i < to; ++i) {
    content::NavigationEntry* entry = controller.GetEntryAtIndex(i);
    if (mark) {
      entry->SetUserData(kAgentTabKey, std::make_unique<AgentEntryMark>());
    } else {
      entry->RemoveUserData(kAgentTabKey);
    }
  }
  SessionService* service = SessionServiceFactory::GetForProfileIfExisting(
      Profile::FromBrowserContext(contents->GetBrowserContext()));
  const SessionID window_id =
      sessions::SessionTabHelper::IdForWindowContainingTab(contents);
  const SessionID tab_id = sessions::SessionTabHelper::IdForTab(contents);
  if (!service || !window_id.is_valid() || !tab_id.is_valid()) {
    return;  // Incognito, or not in a window yet (saved when it is).
  }
  for (int i = from; i < to; ++i) {
    content::NavigationEntry* entry = controller.GetEntryAtIndex(i);
    if (!entry->IsInitialEntry()) {
      service->UpdateTabNavigation(
          window_id, tab_id,
          sessions::ContentSerializedNavigationBuilder::FromNavigationEntry(
              i, entry));
    }
  }
}

// Marks the entries around the current one (as many as the session keeps).
void MarkAround(content::WebContents* contents) {
  const int current = contents->GetController().GetCurrentEntryIndex();
  SetMarks(contents, /*mark=*/true,
           current - sessions::gMaxPersistNavigationCount,
           current + sessions::gMaxPersistNavigationCount);
}

// Shortens how long a lend waits for the extension's first attach (tests):
// milliseconds, never longer than kLendTimeout.
constexpr char kLendTimeoutSwitch[] = "koan-agent-lend-timeout-ms";

// The extensions "Stop all agents" paused (disabled), per profile, for
// "Resume agents".
constexpr char kPausedAgentsPref[] = "koan.agents.paused_extensions";

// An agent extension: one that can use chrome.debugger. "Stop all agents"
// pauses only these; GetAgentExtensions() lists those of them with a toolbar
// action, for lending.
bool IsAgentExtension(const extensions::Extension& extension) {
  return extension.permissions_data()->HasAPIPermission(
      extensions::mojom::APIPermissionID::kDebugger);
}

// Whether a client on `host` shows the agent dot on `contents`: one on the
// tab's page or on the tab itself (IsAgentTab()), not on a frame of it.
bool ShowsDot(content::WebContents* contents,
              content::DevToolsAgentHost& host) {
  return (content::DevToolsAgentHost::HasFor(contents) &&
          content::DevToolsAgentHost::GetOrCreateFor(contents).get() ==
              &host) ||
         content::DevToolsAgentHost::GetForTab(contents).get() == &host;
}

class AgentTabData;

// Every tab's AgentTabData, for "Stop all agents" (a tab may be in no window
// at that moment: mid-drag, a popup not yet inserted).
std::set<AgentTabData*>& AllData() {
  static base::NoDestructor<std::set<AgentTabData*>> all;
  return *all;
}

void StopOtherClientsLater(tabs::TabHandle tab, std::string extension_id);

// Who may drive a tab (AgentGrant), and the lend's timer. A tab without it
// is the user's. A discard replaces the tab's contents: the new contents gets
// a copy without the lends.
class AgentTabData : public content::WebContentsUserData<AgentTabData>,
                     public content::WebContentsObserver {
 public:
  ~AgentTabData() override { AllData().erase(this); }

  AgentGrant& grant() { return grant_; }

  // The tab this data is for (null until the contents is in a tab, and on
  // the old contents of a discard). Kept here so the client's runner never
  // asks a closing tab for its contents.
  tabs::TabHandle tab() const { return tab_; }
  void SetTab(tabs::TabHandle tab) {
    if (tab_ == tabs::TabHandle()) {
      tab_ = tab;
    }
  }

  void Lend(std::string_view extension_id) {
    grant_.Lend(
        extension_id,
        web_contents()->GetPrimaryMainFrame()->GetLastCommittedOrigin());
    lend_timer_.Start(
        FROM_HERE,
        LendTimeout(base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
            kLendTimeoutSwitch)),
        base::BindOnce(&AgentTabData::EndUnusedLends, base::Unretained(this)));
  }

  void Stop() {
    const bool was_marked = grant_.marked();
    grant_.Stop();
    lend_timer_.Stop();
    if (was_marked) {
      SetMarks(web_contents(), /*mark=*/false, 0, 0);
    }
  }

  // A debugger client of `extension_id` attached.
  void Attached(std::string_view extension_id, bool shows_dot) {
    if (grant_.Attached(extension_id, shows_dot)) {
      MarkAround(web_contents());
    }
    if (!grant_.HasUnusedLends()) {
      lend_timer_.Stop();
    }
  }

  // A debugger client of `extension_id` went. Called from the client's
  // destructor, maybe while the tab closes: touches only the grant.
  void Detached(const std::string& extension_id, bool shows_dot) {
    if (grant_.Detached(extension_id, shows_dot)) {
      StopOtherClientsLater(tab_, extension_id);
    }
  }

  // content::WebContentsObserver:
  void NavigationEntryCommitted(
      const content::LoadCommittedDetails& details) override {
    if (grant_.marked() && details.entry) {
      const int index =
          web_contents()->GetController().GetLastCommittedEntryIndex();
      SetMarks(web_contents(), /*mark=*/true, index, index + 1);
    }
  }
  // An unused lend is for the origin the user lent the tab on; a session in
  // progress goes on across sites (a sign-in or payment redirect).
  void DidFinishNavigation(content::NavigationHandle* navigation) override {
    if (grant_.HasUnusedLends() && navigation->IsInPrimaryMainFrame() &&
        navigation->HasCommitted() && !navigation->IsSameDocument()) {
      grant_.Committed(
          navigation->GetRenderFrameHost()->GetLastCommittedOrigin());
      if (!grant_.HasUnusedLends()) {
        lend_timer_.Stop();
      }
    }
  }
  // A page in an agent's tab opened a new tab or window (a link to a new
  // tab, window.open): it is the agent's too. Not a tab that already showed
  // a page (a link captured into an existing app window, a switch to an open
  // tab): that one is the user's.
  void DidOpenRequestedURL(content::WebContents* new_contents,
                           content::RenderFrameHost* source_render_frame_host,
                           const GURL& url,
                           const content::Referrer& referrer,
                           WindowOpenDisposition disposition,
                           ui::PageTransition transition,
                           bool started_from_context_menu,
                           bool renderer_initiated) override {
    if (grant_.stopped() || grant_.opened_by().empty() || !new_contents ||
        new_contents == web_contents()) {
      return;
    }
    content::NavigationEntry* last =
        new_contents->GetController().GetLastCommittedEntry();
    if (last && !last->IsInitialEntry()) {
      return;
    }
    AgentTabData::CreateForWebContents(new_contents);
    AgentTabData* data = AgentTabData::FromWebContents(new_contents);
    if (data->grant_.opened_by().empty()) {
      data->grant_.SetOpenedBy(grant_.opened_by());
    }
  }
  // Called before the new contents has its entries or is in the tab strip.
  // A discard ends every lend (the lent session's clients go with the old
  // contents; fail closed when they don't) and keeps the opener's ownership.
  void AboutToBeDiscarded(content::WebContents* new_contents) override {
    lend_timer_.Stop();
    for (const std::string& extension_id : grant_.EndLends()) {
      StopOtherClientsLater(tab_, extension_id);
    }
    if (new_contents == web_contents()) {
      return;  // Discarded in place: the same data.
    }
    AgentTabData::CreateForWebContents(new_contents);
    AgentTabData* data = AgentTabData::FromWebContents(new_contents);
    data->grant_ = grant_;
    data->grant_.ForgetClients();
    // The old contents' clients detach as it goes: from here on they find
    // the new data by the tab, which has forgotten them.
    data->tab_ = tab_;
    tab_ = tabs::TabHandle();
  }
  // On the new contents, once it has the old one's entries and is in the
  // tab strip: the entries were copied without the mark (the mark isn't
  // cloned, so a duplicated tab is the user's).
  void WasDiscarded() override {
    if (grant_.marked()) {
      MarkAround(web_contents());
    }
  }

 private:
  friend class content::WebContentsUserData<AgentTabData>;

  explicit AgentTabData(content::WebContents* contents)
      : content::WebContentsUserData<AgentTabData>(*contents),
        content::WebContentsObserver(contents) {
    if (tabs::TabInterface* tab =
            tabs::TabInterface::MaybeGetFromContents(contents)) {
      tab_ = tab->GetHandle();
    }
    AllData().insert(this);
  }

  void EndUnusedLends() { grant_.EndUnusedLends(); }

  AgentGrant grant_;
  tabs::TabHandle tab_;
  // A lend that no client has used yet ends when this fires.
  base::OneShotTimer lend_timer_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(AgentTabData);

AgentTabData& DataFor(content::WebContents* contents) {
  AgentTabData::CreateForWebContents(contents);
  return *AgentTabData::FromWebContents(contents);
}

// The data of the tab `tab` is now (a discard moves it to the new contents),
// found without asking the tab for its contents.
AgentTabData* DataForTab(tabs::TabHandle tab) {
  if (tab == tabs::TabHandle()) {
    return nullptr;
  }
  for (AgentTabData* data : AllData()) {
    if (data->tab() == tab) {
      return data;
    }
  }
  return nullptr;
}

// Extensions' debugger clients, each with how to stop it.
class Clients {
 public:
  struct Client {
    std::string extension_id;
    // Compared only; the client holds a reference while it is here.
    raw_ptr<content::DevToolsAgentHost> host;
    base::OnceClosure stop;
  };

  static Clients& Get() {
    static base::NoDestructor<Clients> clients;
    return *clients;
  }

  int Add(Client client) {
    const int id = ++last_id_;
    clients_.emplace(id, std::move(client));
    return id;
  }
  void Remove(int id) { clients_.erase(id); }
  bool empty() const { return clients_.empty(); }

  // Stops the clients attached to `contents` (all when null), of
  // `extension_id` only when it is given. Each stop destroys its client,
  // which removes it from here, so look each one up again.
  void Stop(content::WebContents* contents,
            std::string_view extension_id = {}) {
    std::vector<int> ids;
    for (const auto& [id, client] : clients_) {
      if ((!contents || client.host->GetWebContents() == contents) &&
          (extension_id.empty() || client.extension_id == extension_id)) {
        ids.push_back(id);
      }
    }
    for (int id : ids) {
      auto it = clients_.find(id);
      if (it != clients_.end() && it->second.stop) {
        std::move(it->second.stop).Run();
      }
    }
  }

  // The extensions with a client attached, with the profile of its tab.
  void CollectExtensions(
      std::set<std::pair<Profile*, std::string>>& extensions) const {
    for (const auto& [id, client] : clients_) {
      if (content::WebContents* contents = client.host->GetWebContents()) {
        extensions.emplace(
            Profile::FromBrowserContext(contents->GetBrowserContext())
                ->GetOriginalProfile(),
            client.extension_id);
      }
    }
  }

 private:
  std::map<int, Client> clients_;
  int last_id_ = 0;
};

// A lend ended while the extension still had clients on the tab that show no
// dot (frames), or a discard ended it: they are stopped, in a task of their
// own (this runs while a client is being destroyed), unless the extension
// may use the tab again by then.
void StopOtherClientsLater(tabs::TabHandle tab, std::string extension_id) {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](tabs::TabHandle tab, const std::string& extension_id) {
                       AgentTabData* data = DataForTab(tab);
                       if (data && !data->grant().Allows(extension_id,
                                                         /*shows_dot=*/true)) {
                         Clients::Get().Stop(data->web_contents(),
                                             extension_id);
                       }
                     },
                     tab, std::move(extension_id)));
}

// Clients other than extensions (a program on the remote debugging port) on
// `tabs`, their frames and their tab targets: detached. Not on a tab where
// the user's own DevTools window is open: its sessions are on the same
// hosts. Asks DevTools for its hosts once.
void ForceDetachOthers(const std::set<content::WebContents*>& tabs) {
  auto users_devtools = [](content::WebContents* contents) {
    return !!DevToolsWindow::GetInstanceForInspectedWebContents(contents);
  };
  for (const scoped_refptr<content::DevToolsAgentHost>& host :
       content::DevToolsAgentHost::GetAll()) {
    content::WebContents* contents = host->GetWebContents();
    if (contents && host->IsAttached() && tabs.contains(contents) &&
        !users_devtools(contents)) {
      host->ForceDetachAllSessions();
    }
  }
  for (content::WebContents* contents : tabs) {
    if (users_devtools(contents)) {
      continue;
    }
    if (scoped_refptr<content::DevToolsAgentHost> tab =
            content::DevToolsAgentHost::GetForTab(contents)) {
      tab->ForceDetachAllSessions();
    }
  }
}

// Whether a DevTools client other than the user's own DevTools window is on
// a tab: an extension's or a remote one. DevTools can't say whose a session
// is, so a tab with the user's DevTools open counts as the user's (an
// extension's client there is in Clients).
bool AnyOtherClientOnTabs() {
  if (!AnyAgentTabs()) {
    return false;  // No client anywhere.
  }
  auto counts = [](content::WebContents* contents) {
    return contents && tabs::TabInterface::MaybeGetFromContents(contents) &&
           !DevToolsWindow::GetInstanceForInspectedWebContents(contents);
  };
  for (const scoped_refptr<content::DevToolsAgentHost>& host :
       content::DevToolsAgentHost::GetAll()) {
    if (host->IsAttached() && counts(host->GetWebContents())) {
      return true;
    }
  }
  for (BrowserWindowInterface* browser : GetAllBrowserWindowInterfaces()) {
    TabStripModel* model = browser->GetTabStripModel();
    for (int i = 0; model && i < model->count(); ++i) {
      content::WebContents* contents = model->GetWebContentsAt(i);
      scoped_refptr<content::DevToolsAgentHost> tab =
          content::DevToolsAgentHost::GetForTab(contents);
      if (tab && tab->IsAttached() && counts(contents)) {
        return true;
      }
    }
  }
  return false;
}

// Paused agents --------------------------------------------------------------

base::RepeatingCallbackList<void(BrowserWindowInterface*, int)>&
AgentsStoppedCallbacks() {
  static base::NoDestructor<
      base::RepeatingCallbackList<void(BrowserWindowInterface*, int)>>
      callbacks;
  return *callbacks;
}

// Whether "Resume agents" may still turn `extension_id` on: it is installed
// and still off because of a user's action (Stop all's reason).
bool IsStillPaused(Profile* profile, const std::string& extension_id) {
  return extensions::ExtensionRegistry::Get(profile)
             ->disabled_extensions()
             .Contains(extension_id) &&
         extensions::ExtensionPrefs::Get(profile)->HasDisableReason(
             extension_id, extensions::disable_reason::DISABLE_USER_ACTION);
}

void ForgetPaused(Profile* profile, const std::string& extension_id) {
  if (std::ranges::none_of(profile->GetPrefs()->GetList(kPausedAgentsPref),
                           [&extension_id](const base::Value& id) {
                             return id.is_string() &&
                                    id.GetString() == extension_id;
                           })) {
    return;
  }
  ScopedListPrefUpdate(profile->GetPrefs(), kPausedAgentsPref)
      ->EraseValue(base::Value(extension_id));
}

// Drops an extension from the paused list when the user turns it on or
// removes it (chrome://extensions), so "Resume agents" never turns on one
// the user turned off again later.
class PausedAgentsWatcher : public extensions::ExtensionRegistryObserver {
 public:
  static PausedAgentsWatcher& Get() {
    static base::NoDestructor<PausedAgentsWatcher> watcher;
    return *watcher;
  }

  void Watch(Profile* profile) {
    auto* registry = extensions::ExtensionRegistry::Get(profile);
    if (registry && !observations_.IsObservingSource(registry)) {
      observations_.AddObservation(registry);
    }
  }

  // extensions::ExtensionRegistryObserver:
  void OnExtensionLoaded(content::BrowserContext* context,
                         const extensions::Extension* extension) override {
    ForgetPaused(Profile::FromBrowserContext(context)->GetOriginalProfile(),
                 extension->id());
  }
  void OnExtensionUninstalled(content::BrowserContext* context,
                              const extensions::Extension* extension,
                              extensions::UninstallReason reason) override {
    ForgetPaused(Profile::FromBrowserContext(context)->GetOriginalProfile(),
                 extension->id());
  }
  void OnShutdown(extensions::ExtensionRegistry* registry) override {
    observations_.RemoveObservation(registry);
  }

 private:
  base::ScopedMultiSourceObservation<extensions::ExtensionRegistry,
                                     extensions::ExtensionRegistryObserver>
      observations_{this};
};

// The original profiles of the open windows.
std::set<Profile*> WindowProfiles() {
  std::set<Profile*> profiles;
  for (BrowserWindowInterface* browser : GetAllBrowserWindowInterfaces()) {
    profiles.insert(browser->GetProfile()->GetOriginalProfile());
  }
  return profiles;
}

// The ids in `profile`'s paused list that "Resume agents" may still turn on;
// drops the others from the list.
std::vector<std::string> PausedAgents(Profile* profile) {
  PausedAgentsWatcher::Get().Watch(profile);
  std::vector<std::string> paused;
  bool stale = false;
  for (const base::Value& id :
       profile->GetPrefs()->GetList(kPausedAgentsPref)) {
    if (id.is_string() && IsStillPaused(profile, id.GetString())) {
      paused.push_back(id.GetString());
    } else {
      stale = true;
    }
  }
  if (stale) {
    base::ListValue kept;
    for (const std::string& id : paused) {
      kept.Append(id);
    }
    profile->GetPrefs()->SetList(kPausedAgentsPref, std::move(kept));
  }
  return paused;
}

}  // namespace

void OnExtensionOpenedTab(std::string_view extension_id,
                          content::WebContents* contents) {
  if (!contents || extension_id.empty()) {
    return;
  }
  // Only a tab that is new (not one an existing page was captured into).
  content::NavigationEntry* last =
      contents->GetController().GetLastCommittedEntry();
  if (last && !last->IsInitialEntry()) {
    return;
  }
  RegisterEntryHandler();
  DataFor(contents).grant().SetOpenedBy(extension_id);
}

bool MayExtensionDebug(std::string_view extension_id,
                       content::DevToolsAgentHost& host,
                       std::string* error) {
  content::WebContents* contents = host.GetWebContents();
  if (!contents || !tabs::TabInterface::MaybeGetFromContents(contents)) {
    *error = "Koan lets extensions debug only browser tabs.";
    return false;
  }
  AgentTabData* data = AgentTabData::FromWebContents(contents);
  if (data && data->grant().Allows(extension_id, ShowsDot(contents, host))) {
    return true;
  }
  *error =
      "This tab is the user's: Koan lets an agent use only the tabs it opened, "
      "or a tab the user lends it (tab menu, \"Let ... use this tab\"). Open a "
      "new tab instead, or ask the user to lend this one.";
  return false;
}

base::ScopedClosureRunner OnExtensionDebuggerAttached(
    std::string_view extension_id,
    content::DevToolsAgentHost& host,
    base::OnceClosure stop) {
  // The tab, not its contents: a discard replaces the contents (and detaches
  // this client), and the tab's data moves to the new one.
  tabs::TabHandle tab;
  bool shows_dot = false;
  if (content::WebContents* contents = host.GetWebContents()) {
    shows_dot = ShowsDot(contents, host);
    tabs::TabInterface* tab_interface =
        tabs::TabInterface::MaybeGetFromContents(contents);
    if (AgentTabData* data = AgentTabData::FromWebContents(contents)) {
      if (tab_interface) {
        data->SetTab(tab_interface->GetHandle());
      }
      tab = data->tab();
      data->Attached(extension_id, shows_dot);
    }
  }
  const int id =
      Clients::Get().Add({std::string(extension_id), &host, std::move(stop)});
  // The client went (detached by the extension, by the user's stop, or with
  // its target, maybe as its tab closes): when it was the last one that
  // showed the dot, the lend ends with it.
  return base::ScopedClosureRunner(base::BindOnce(
      [](int id, tabs::TabHandle tab, const std::string& extension_id,
         bool shows_dot) {
        Clients::Get().Remove(id);
        if (AgentTabData* data = DataForTab(tab)) {
          data->Detached(extension_id, shows_dot);
        }
      },
      id, tab, std::string(extension_id), shows_dot));
}

void DropAgentTabs(
    std::vector<std::unique_ptr<sessions::SessionWindow>>& windows) {
  auto is_agent_tab = [](const std::unique_ptr<sessions::SessionTab>& tab) {
    return std::ranges::any_of(
        tab->navigations, [](const sessions::SerializedNavigationEntry& nav) {
          return nav.extended_info_map().contains(kAgentTabKey);
        });
  };
  for (auto& window : windows) {
    std::vector<std::unique_ptr<sessions::SessionTab>>& tabs = window->tabs;
    if (std::ranges::none_of(tabs, is_agent_tab)) {
      continue;
    }
    // Keep the selected tab selected; when it goes, the user's tab before it
    // (or the first one) is.
    const int selected = window->selected_tab_index;
    int new_selected = 0;
    std::vector<std::unique_ptr<sessions::SessionTab>> kept;
    for (int i = 0; i < static_cast<int>(tabs.size()); ++i) {
      if (is_agent_tab(tabs[i])) {
        continue;
      }
      if (i <= selected) {
        new_selected = static_cast<int>(kept.size());
      }
      kept.push_back(std::move(tabs[i]));
    }
    tabs = std::move(kept);
    window->selected_tab_index = new_selected;
    // Restore expects every group it is told about to hold a tab (an agent's
    // group, "Agents", is usually left empty).
    std::erase_if(window->tab_groups,
                  [&tabs](const std::unique_ptr<sessions::SessionTabGroup>& g) {
                    return std::ranges::none_of(
                        tabs,
                        [&g](const std::unique_ptr<sessions::SessionTab>& tab) {
                          return tab->group == g->id;
                        });
                  });
  }
  std::erase_if(windows, [](const std::unique_ptr<sessions::SessionWindow>& w) {
    return w->tabs.empty();
  });
}

bool IsHeldByAgent(content::WebContents* contents) {
  if (!contents) {
    return false;
  }
  AgentTabData* data = AgentTabData::FromWebContents(contents);
  return (data && data->grant().HasGrant()) || IsAgentTab(contents);
}

void StopAgentsInTab(content::WebContents* contents) {
  if (!contents) {
    return;
  }
  // Refuse first, so an extension that tries again at once is refused.
  DataFor(contents).Stop();
  Clients::Get().Stop(contents);
  ForceDetachOthers({contents});
}

bool AnyAgentsToStop() {
  return std::ranges::any_of(
             AllData(),
             [](AgentTabData* data) { return data->grant().HasGrant(); }) ||
         !Clients::Get().empty() || AnyOtherClientOnTabs();
}

void StopAllAgents(BrowserWindowInterface* window) {
  // The extensions that hold a tab or have a client on one, paused below if
  // they are agents; collected first.
  std::set<std::pair<Profile*, std::string>> extensions;
  Clients::Get().CollectExtensions(extensions);
  std::set<content::WebContents*> tabs;
  const std::vector<AgentTabData*> all(AllData().begin(), AllData().end());
  for (AgentTabData* data : all) {
    Profile* profile =
        Profile::FromBrowserContext(data->web_contents()->GetBrowserContext())
            ->GetOriginalProfile();
    for (const std::string& holder : data->grant().Holders()) {
      extensions.emplace(profile, holder);
    }
    data->Stop();
    tabs.insert(data->web_contents());
  }
  for (BrowserWindowInterface* browser : GetAllBrowserWindowInterfaces()) {
    TabStripModel* model = browser->GetTabStripModel();
    for (int i = 0; model && i < model->count(); ++i) {
      tabs.insert(model->GetWebContentsAt(i));
    }
  }
  // Extensions hear "canceled_by_user" before anything else detaches them.
  Clients::Get().Stop(nullptr);
  ForceDetachOthers(tabs);
  // Paused, so an agent can't open new tabs at once either: only agent
  // extensions (chrome.debugger). Another extension that opened a tab lost
  // that tab's grant above and stays on. "Resume agents" turns these back
  // on.
  int paused = 0;
  for (const auto& [profile, extension_id] : extensions) {
    const extensions::Extension* extension =
        extensions::ExtensionRegistry::Get(profile)
            ->enabled_extensions()
            .GetByID(extension_id);
    auto* registrar = extensions::ExtensionRegistrar::Get(profile);
    if (!extension || !IsAgentExtension(*extension) || !registrar) {
      continue;
    }
    registrar->DisableExtension(
        extension_id, {extensions::disable_reason::DISABLE_USER_ACTION});
    // Policy can keep an extension on.
    if (!IsStillPaused(profile, extension_id)) {
      continue;
    }
    PausedAgentsWatcher::Get().Watch(profile);
    ScopedListPrefUpdate update(profile->GetPrefs(), kPausedAgentsPref);
    if (std::ranges::none_of(*update, [&extension_id](const base::Value& id) {
          return id.is_string() && id.GetString() == extension_id;
        })) {
      update->Append(extension_id);
    }
    ++paused;
  }
  AgentsStoppedCallbacks().Notify(window, paused);
}

base::CallbackListSubscription AddAgentsStoppedCallback(
    base::RepeatingCallback<void(BrowserWindowInterface*, int)> callback) {
  return AgentsStoppedCallbacks().Add(std::move(callback));
}

bool HasPausedAgents() {
  return std::ranges::any_of(WindowProfiles(), [](Profile* profile) {
    return !PausedAgents(profile).empty();
  });
}

void ResumeAgents() {
  for (Profile* profile : WindowProfiles()) {
    const std::vector<std::string> paused = PausedAgents(profile);
    profile->GetPrefs()->ClearPref(kPausedAgentsPref);
    auto* registrar = extensions::ExtensionRegistrar::Get(profile);
    for (const std::string& extension_id : paused) {
      if (registrar) {
        registrar->EnableExtension(extension_id);
      }
    }
  }
}

void WatchPausedAgents(content::BrowserContext* context) {
  if (context) {
    PausedAgentsWatcher::Get().Watch(
        Profile::FromBrowserContext(context)->GetOriginalProfile());
  }
}

void RegisterAgentScopePrefs(PrefRegistrySimple* registry) {
  registry->RegisterListPref(kPausedAgentsPref);
}

void LendTab(std::string_view extension_id, content::WebContents* contents) {
  if (!contents) {
    return;
  }
  const extensions::Extension* extension =
      extensions::ExtensionRegistry::Get(contents->GetBrowserContext())
          ->enabled_extensions()
          .GetByID(std::string(extension_id));
  if (!extension) {
    return;
  }
  DataFor(contents).Lend(extension_id);
  if (auto* runner =
          extensions::ExtensionActionRunner::GetForWebContents(contents)) {
    runner->RunAction(extension, /*grant_tab_permissions=*/false);
  }
}

std::vector<AgentExtension> GetAgentExtensions(content::WebContents* contents) {
  std::vector<AgentExtension> result;
  if (!contents) {
    return result;
  }
  content::BrowserContext* context = contents->GetBrowserContext();
  auto* actions = extensions::ExtensionActionManager::Get(context);
  for (const auto& extension :
       extensions::ExtensionRegistry::Get(context)->enabled_extensions()) {
    if (IsAgentExtension(*extension) &&
        actions->GetExtensionAction(*extension)) {
      result.push_back({extension->id(), base::UTF8ToUTF16(extension->name())});
    }
  }
  std::ranges::sort(result, {}, &AgentExtension::id);
  return result;
}

}  // namespace koan
