// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_agent_tabs.h"

#include <map>
#include <set>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/devtools/devtools_window.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/devtools_agent_host_observer.h"
#include "content/public/browser/web_contents.h"
#include "koan/browser/koan_agent_grant.h"

namespace koan {

namespace {

// Follows DevTools clients coming and going. Created on first use and never
// destroyed, like DevTools' own registries.
class AgentTabsWatcher : public content::DevToolsAgentHostObserver {
 public:
  static AgentTabsWatcher& Get() {
    static base::NoDestructor<AgentTabsWatcher> watcher;
    return *watcher;
  }

  AgentTabsWatcher() { content::DevToolsAgentHost::AddObserver(this); }

  base::CallbackListSubscription Add(base::RepeatingClosure callback) {
    return callbacks_.Add(std::move(callback));
  }

  bool AnyAttached() const {
    return !attached_.empty() || !extension_clients_.empty();
  }

  void AddExtensionClient(content::DevToolsAgentHost* host) {
    ++extension_clients_[host];
    Schedule();
  }

  void RemoveExtensionClient(content::DevToolsAgentHost* host) {
    auto it = extension_clients_.find(host);
    if (it == extension_clients_.end()) {
      return;
    }
    if (--it->second == 0) {
      extension_clients_.erase(it);
    }
    Schedule();
  }

  bool HasExtensionClient(
      const scoped_refptr<content::DevToolsAgentHost>& host) const {
    return host && extension_clients_.contains(host.get());
  }

  std::set<content::WebContents*> GetAgentWebContents() const {
    std::set<content::WebContents*> result;
    auto check_host = [&](content::DevToolsAgentHost* host) {
      if (!host) {
        return;
      }
      const std::string type = host->GetType();
      if (type != content::DevToolsAgentHost::kTypePage &&
          type != content::DevToolsAgentHost::kTypeTab) {
        return;
      }
      content::WebContents* contents = host->GetWebContents();
      if (contents && IsAgentTab(contents)) {
        result.insert(contents);
      }
    };
    for (content::DevToolsAgentHost* host : attached_) {
      check_host(host);
    }
    for (const auto& [host, _] : extension_clients_) {
      check_host(host);
    }
    return result;
  }

  // content::DevToolsAgentHostObserver:
  void DevToolsAgentHostAttached(content::DevToolsAgentHost* host) override {
    attached_.insert(host);
    Schedule();
  }
  void DevToolsAgentHostDetached(content::DevToolsAgentHost* host) override {
    attached_.erase(host);
    Schedule();
  }
  void DevToolsAgentHostDestroyed(content::DevToolsAgentHost* host) override {
    attached_.erase(host);
    Schedule();
  }

 private:
  // A client attaching to a tab attaches to its page too (and a user's
  // DevTools window registers before it attaches): one notification per
  // burst, after the hosts have settled.
  void Schedule() {
    if (scheduled_) {
      return;
    }
    scheduled_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&AgentTabsWatcher::Notify, weak_factory_.GetWeakPtr()));
  }

  void Notify() {
    scheduled_ = false;
    callbacks_.Notify();
  }

  base::RepeatingClosureList callbacks_;
  // Hosts with a client, of any kind (pages, tabs, workers).
  // GetAgentWebContents() dereferences stored hosts and relies on
  // DevToolsAgentHostDestroyed() removing each host before destruction.
  std::set<raw_ptr<content::DevToolsAgentHost>> attached_;
  // Dot-showing hosts with an extension debugger client attached, by count.
  // Kept so IsAgentTab() still shows the dot when the user's DevTools is also
  // open on the same tab (DevToolsAgentHostObserver only notifies on 0<->1).
  // GetAgentWebContents() dereferences stored hosts and relies on
  // TrackExtensionAgentClient()'s cleanup removing each host before
  // destruction.
  std::map<raw_ptr<content::DevToolsAgentHost>, int> extension_clients_;
  bool scheduled_ = false;
  base::WeakPtrFactory<AgentTabsWatcher> weak_factory_{this};
};

scoped_refptr<content::DevToolsAgentHost> PageHost(
    content::WebContents* contents) {
  return content::DevToolsAgentHost::HasFor(contents)
             ? content::DevToolsAgentHost::GetOrCreateFor(contents)
             : nullptr;
}

scoped_refptr<content::DevToolsAgentHost> TabHost(
    content::WebContents* contents) {
  return content::DevToolsAgentHost::GetForTab(contents);
}

bool Attached(const scoped_refptr<content::DevToolsAgentHost>& host) {
  return host && host->IsAttached();
}

}  // namespace

bool AnyAgentTabs() {
  return AgentTabsWatcher::Get().AnyAttached();
}

std::set<content::WebContents*> GetAgentWebContents() {
  return AgentTabsWatcher::Get().GetAgentWebContents();
}

bool IsAgentDotHost(content::WebContents* contents,
                    content::DevToolsAgentHost& host) {
  if (!contents) {
    return false;
  }
  return PageHost(contents).get() == &host || TabHost(contents).get() == &host;
}

base::ScopedClosureRunner TrackExtensionAgentClient(
    content::DevToolsAgentHost& host) {
  AgentTabsWatcher::Get().AddExtensionClient(&host);
  return base::ScopedClosureRunner(base::BindOnce(
      [](content::DevToolsAgentHost* host) {
        AgentTabsWatcher::Get().RemoveExtensionClient(host);
      },
      // Safe: the caller's client holds a scoped_refptr to `host` until after
      // this runner runs (OnExtensionDebuggerAttached).
      base::Unretained(&host)));
}

bool IsAgentTab(content::WebContents* contents) {
  if (!contents) {
    return false;
  }
  // The page target (chrome.debugger, Target.attachToTarget on a page) or
  // the tab target (clients that attach to tabs first).
  scoped_refptr<content::DevToolsAgentHost> page = PageHost(contents);
  scoped_refptr<content::DevToolsAgentHost> tab = TabHost(contents);
  auto& watcher = AgentTabsWatcher::Get();
  const bool has_extension =
      watcher.HasExtensionClient(page) || watcher.HasExtensionClient(tab);
  const bool has_any = Attached(page) || Attached(tab);
  const bool has_user_devtools =
      DevToolsWindow::GetInstanceForInspectedWebContents(contents) != nullptr;
  return TabShowsAgentDot(has_extension, has_any, has_user_devtools);
}

base::CallbackListSubscription AddAgentTabsChangedCallback(
    base::RepeatingClosure callback) {
  return AgentTabsWatcher::Get().Add(std::move(callback));
}

}  // namespace koan
