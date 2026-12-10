// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_AGENT_GRANT_H_
#define KOAN_BROWSER_KOAN_AGENT_GRANT_H_

#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>

namespace koan {

// Which extensions may attach chrome.debugger to one tab, and whether the tab
// is an agent's for session restore (koan_agent_scope.cc keeps one per tab).
// A plain value: a discarded tab's new contents gets a copy.
//
// - The extension that opened the tab may drive it until the user stops it.
// - A lend is a lease: it ends when the extension's last debugger client on
//   the tab goes (it detached, or was detached), when the tab commits a page
//   on another site, or when the user stops agents in it.
// - Once the opener has attached, the tab is the agent's and is not restored
//   after a restart; once the user stops it, it is the user's for good.
// Note: .agents/notes/features/agents.md
class AgentGrant {
 public:
  AgentGrant();
  AgentGrant(const AgentGrant&);
  AgentGrant& operator=(const AgentGrant&);
  ~AgentGrant();

  // Whether `extension_id` may attach now.
  bool Allows(std::string_view extension_id) const;
  // Whether any extension may attach now.
  bool HasGrant() const;
  // The extensions that may attach now.
  std::set<std::string, std::less<>> Holders() const;

  void SetOpenedBy(std::string_view extension_id);
  const std::string& opened_by() const { return opened_by_; }
  bool stopped() const { return stopped_; }
  bool HasLends() const { return !lent_to_.empty(); }

  void Lend(std::string_view extension_id);
  // The tab committed a page on another site than the lend's.
  void EndLends();
  // The user stopped agents in the tab: lends end, the opener is refused,
  // and the tab is the user's for restore.
  void Stop();

  // A debugger client of `extension_id` attached. Returns true when the tab
  // has just become the agent's (the opener's first attach): its entries
  // need the not-restored mark from now on.
  bool Attached(std::string_view extension_id);
  // A debugger client of `extension_id` went. Its last one ends its lend.
  void Detached(std::string_view extension_id);

  // Whether the tab's navigation entries carry the not-restored mark.
  bool marked() const { return driven_ && !stopped_; }

 private:
  std::string opened_by_;
  std::set<std::string, std::less<>> lent_to_;
  // Debugger clients attached to the tab, per extension.
  std::map<std::string, int, std::less<>> clients_;
  bool stopped_ = false;
  bool driven_ = false;
};

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_AGENT_GRANT_H_
