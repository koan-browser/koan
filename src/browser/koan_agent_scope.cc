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

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/no_destructor.h"
#include "base/strings/utf_string_conversions.h"
#include "base/supports_user_data.h"
#include "chrome/browser/devtools/devtools_window.h"
#include "chrome/browser/extensions/extension_action_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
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
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "extensions/browser/extension_action_manager.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/common/extension.h"
#include "extensions/common/mojom/api_permission_id.mojom-shared.h"
#include "extensions/common/permissions/permissions_data.h"
#include "koan/browser/koan_agent_tabs.h"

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

// Marks entries [from, to) of `contents` and tells the session about them
// again, now with the mark.
void MarkEntries(content::WebContents* contents, int from, int to) {
  content::NavigationController& controller = contents->GetController();
  from = std::max(from, 0);
  to = std::min(to, controller.GetEntryCount());
  for (int i = from; i < to; ++i) {
    controller.GetEntryAtIndex(i)->SetUserData(
        kAgentTabKey, std::make_unique<AgentEntryMark>());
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

// Who may drive a tab. A tab without it is the user's.
class AgentTabData : public content::WebContentsUserData<AgentTabData>,
                     public content::WebContentsObserver {
 public:
  ~AgentTabData() override = default;

  bool Allows(std::string_view extension_id) const {
    return lent_to_.contains(std::string(extension_id)) ||
           (!stopped_ && opened_by_ == extension_id);
  }
  bool HasGrant() const {
    return !lent_to_.empty() || (!stopped_ && !opened_by_.empty());
  }

  void SetOpenedBy(std::string_view extension_id) {
    opened_by_ = std::string(extension_id);
  }
  void Lend(std::string_view extension_id) {
    lent_to_.insert(std::string(extension_id));
  }
  void Stop() {
    stopped_ = true;
    lent_to_.clear();
  }

  // The extension that opened the tab attached to it: from now on the tab
  // isn't restored after a restart.
  void Driven(std::string_view extension_id) {
    if (driven_ || opened_by_ != extension_id) {
      return;
    }
    driven_ = true;
    const int current = web_contents()->GetController().GetCurrentEntryIndex();
    MarkEntries(web_contents(), current - sessions::gMaxPersistNavigationCount,
                current + sessions::gMaxPersistNavigationCount);
  }

  // content::WebContentsObserver:
  void NavigationEntryCommitted(
      const content::LoadCommittedDetails& details) override {
    if (driven_ && details.entry) {
      const int index =
          web_contents()->GetController().GetLastCommittedEntryIndex();
      MarkEntries(web_contents(), index, index + 1);
    }
  }
  // A page in an agent's tab opened a tab or window (a link to a new tab,
  // window.open): it is the agent's too.
  void DidOpenRequestedURL(content::WebContents* new_contents,
                           content::RenderFrameHost* source_render_frame_host,
                           const GURL& url,
                           const content::Referrer& referrer,
                           WindowOpenDisposition disposition,
                           ui::PageTransition transition,
                           bool started_from_context_menu,
                           bool renderer_initiated) override {
    if (stopped_ || opened_by_.empty() || !new_contents ||
        new_contents == web_contents()) {
      return;
    }
    AgentTabData::CreateForWebContents(new_contents);
    AgentTabData* data = AgentTabData::FromWebContents(new_contents);
    if (data->opened_by_.empty()) {
      data->SetOpenedBy(opened_by_);
    }
  }

 private:
  friend class content::WebContentsUserData<AgentTabData>;

  explicit AgentTabData(content::WebContents* contents)
      : content::WebContentsUserData<AgentTabData>(*contents),
        content::WebContentsObserver(contents) {}

  std::string opened_by_;
  std::set<std::string, std::less<>> lent_to_;
  bool stopped_ = false;
  bool driven_ = false;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(AgentTabData);

AgentTabData& DataFor(content::WebContents* contents) {
  AgentTabData::CreateForWebContents(contents);
  return *AgentTabData::FromWebContents(contents);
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

  // Stops the clients attached to `contents` (all when null). Each stop
  // destroys its client, which removes it from here, so look each one up
  // again.
  void Stop(content::WebContents* contents) {
    std::vector<int> ids;
    for (const auto& [id, client] : clients_) {
      if (!contents || client.host->GetWebContents() == contents) {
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

 private:
  std::map<int, Client> clients_;
  int last_id_ = 0;
};

void ForceDetachOthers(content::WebContents* contents) {
  // Clients other than extensions (a program on the remote debugging port):
  // detached, never the user's own DevTools window.
  if (!IsAgentTab(contents)) {
    return;
  }
  if (content::DevToolsAgentHost::HasFor(contents)) {
    content::DevToolsAgentHost::GetOrCreateFor(contents)
        ->ForceDetachAllSessions();
  }
  if (scoped_refptr<content::DevToolsAgentHost> tab =
          content::DevToolsAgentHost::GetForTab(contents)) {
    tab->ForceDetachAllSessions();
  }
}

}  // namespace

void OnExtensionOpenedTab(const extensions::Extension* extension,
                          content::WebContents* contents) {
  if (!extension || !contents) {
    return;
  }
  RegisterEntryHandler();
  DataFor(contents).SetOpenedBy(extension->id());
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
  if (data && data->Allows(extension_id)) {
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
  if (content::WebContents* contents = host.GetWebContents()) {
    if (AgentTabData* data = AgentTabData::FromWebContents(contents)) {
      data->Driven(extension_id);
    }
  }
  const int id =
      Clients::Get().Add({std::string(extension_id), &host, std::move(stop)});
  return base::ScopedClosureRunner(
      base::BindOnce([](int id) { Clients::Get().Remove(id); }, id));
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
  return (data && data->HasGrant()) || IsAgentTab(contents);
}

void StopAgentsInTab(content::WebContents* contents) {
  if (!contents) {
    return;
  }
  // Refuse first, so an extension that tries again at once is refused.
  DataFor(contents).Stop();
  Clients::Get().Stop(contents);
  ForceDetachOthers(contents);
}

void StopAllAgents() {
  std::vector<content::WebContents*> tabs;
  for (BrowserWindowInterface* browser : GetAllBrowserWindowInterfaces()) {
    TabStripModel* model = browser->GetTabStripModel();
    for (int i = 0; model && i < model->count(); ++i) {
      content::WebContents* contents = model->GetWebContentsAt(i);
      if (AgentTabData* data = AgentTabData::FromWebContents(contents)) {
        data->Stop();
      }
      tabs.push_back(contents);
    }
  }
  // Extensions hear "canceled_by_user" before anything else detaches them.
  Clients::Get().Stop(nullptr);
  for (content::WebContents* contents : tabs) {
    ForceDetachOthers(contents);
  }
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
    if (extension->permissions_data()->HasAPIPermission(
            extensions::mojom::APIPermissionID::kDebugger) &&
        actions->GetExtensionAction(*extension)) {
      result.push_back({extension->id(), base::UTF8ToUTF16(extension->name())});
    }
  }
  std::ranges::sort(result, {}, &AgentExtension::id);
  return result;
}

}  // namespace koan
