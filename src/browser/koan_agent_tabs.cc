// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_agent_tabs.h"

#include <set>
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

  bool AnyAttached() const { return !attached_.empty(); }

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
  // Hosts with a client, of any kind (pages, tabs, workers). Only compared,
  // never dereferenced.
  std::set<raw_ptr<content::DevToolsAgentHost>> attached_;
  bool scheduled_ = false;
  base::WeakPtrFactory<AgentTabsWatcher> weak_factory_{this};
};

bool Attached(const scoped_refptr<content::DevToolsAgentHost>& host) {
  return host && host->IsAttached();
}

}  // namespace

bool AnyAgentTabs() {
  return AgentTabsWatcher::Get().AnyAttached();
}

bool IsAgentTab(content::WebContents* contents) {
  if (!contents ||
      DevToolsWindow::GetInstanceForInspectedWebContents(contents)) {
    return false;
  }
  // The page target (chrome.debugger, Target.attachToTarget on a page) or
  // the tab target (clients that attach to tabs first).
  return (content::DevToolsAgentHost::HasFor(contents) &&
          Attached(content::DevToolsAgentHost::GetOrCreateFor(contents))) ||
         Attached(content::DevToolsAgentHost::GetForTab(contents));
}

base::CallbackListSubscription AddAgentTabsChangedCallback(
    base::RepeatingClosure callback) {
  return AgentTabsWatcher::Get().Add(std::move(callback));
}

}  // namespace koan
