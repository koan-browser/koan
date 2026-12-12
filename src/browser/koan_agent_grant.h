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
#include <vector>

#include "base/time/time.h"
#include "url/origin.h"

namespace koan {

// How long a lend waits for the extension's first attach.
inline constexpr base::TimeDelta kLendTimeout = base::Seconds(60);

// The lend timeout for the value of the --koan-agent-lend-timeout-ms switch
// (tests): a whole number of milliseconds below kLendTimeout shortens it;
// anything else (empty, not a number, negative, longer) is kLendTimeout.
base::TimeDelta LendTimeout(std::string_view switch_value);

// Whether the agent dot shows on a tab: true whenever an agent client (not the
// user's own DevTools window) is attached to a dot host of the tab (even if the
// user's DevTools is also open), or another client (remote debugging) is
// attached while the user's DevTools is not open. The user's DevTools alone
// never shows the dot.
bool TabShowsAgentDot(bool has_extension_dot_client,
                      bool has_any_dot_host_attached,
                      bool has_user_devtools);

// Which extensions may attach chrome.debugger to one tab, and whether the tab
// is an agent's for session restore (koan_agent_scope.cc keeps one per tab).
// A plain value: the owner runs the lend's timer and passes in what happened.
//
// - The extension that opened the tab may drive it until the user stops it.
// - A lend is one visible session. It starts when the user lends the tab and
//   is unused until the extension attaches a client that shows the agent dot
//   (one on the tab's page or on the tab itself). An unused lend ends when
//   its time runs out (the owner calls EndUnusedLends()) or when the tab
//   commits a page from another origin. A lend in use lasts while the
//   extension has a client that shows the dot, on any site; it ends when the
//   last of those goes, and the extension's other clients on the tab (frame
//   targets) are then stopped by the owner. Stop ends it at any time.
// - Once the opener has attached, the tab is the agent's and is not restored
//   after a restart; once the user stops it, it is the user's for good.
// Note: .agents/notes/features/agents.md
class AgentGrant {
 public:
  AgentGrant();
  AgentGrant(const AgentGrant&);
  AgentGrant& operator=(const AgentGrant&);
  ~AgentGrant();

  // Whether `extension_id` may attach now, to a host that shows the dot
  // (`shows_dot`) or to another one of the tab's (a frame). A lent
  // extension reaches frames only during its session, once a client of it
  // shows the dot.
  bool Allows(std::string_view extension_id, bool shows_dot) const;
  // Whether any extension may attach now (a lend, used or not, or the
  // opener's ownership).
  bool HasGrant() const;
  // The extensions that may attach now.
  std::set<std::string, std::less<>> Holders() const;

  void SetOpenedBy(std::string_view extension_id);
  const std::string& opened_by() const { return opened_by_; }
  bool stopped() const { return stopped_; }
  // Whether a lend is waiting for its first client that shows the dot.
  bool HasUnusedLends() const;

  // A new lend to `extension_id`, made while the tab shows `origin`.
  void Lend(std::string_view extension_id, const url::Origin& origin);
  // The lend's time ran out: the lends that were never used end.
  void EndUnusedLends();
  // The tab committed a page from `origin`: an unused lend made on another
  // origin ends. A lend in use continues.
  void Committed(const url::Origin& origin);
  // Every lend ends (a discard). Returns the extensions it ended, whose
  // remaining clients the owner stops.
  std::vector<std::string> EndLends();
  // The clients are gone with the contents they were on (the copy a discard
  // gives the new contents).
  void ForgetClients();
  // The user stopped agents in the tab: lends end, the opener is refused,
  // and the tab is the user's for restore.
  void Stop();

  // A debugger client of `extension_id` attached. Returns true when the tab
  // has just become the agent's (the opener's first attach): its entries
  // need the not-restored mark from now on.
  bool Attached(std::string_view extension_id, bool shows_dot);
  // A debugger client of `extension_id` went. When it was the extension's
  // last one that showed the dot, its lend ends; returns true when the
  // extension then still has other clients on the tab (the owner stops
  // them).
  bool Detached(std::string_view extension_id, bool shows_dot);

  // Whether the tab's navigation entries carry the not-restored mark.
  bool marked() const { return driven_ && !stopped_; }

 private:
  struct LendState {
    url::Origin origin;
    bool used = false;
  };
  struct ClientCount {
    int dot = 0;
    int other = 0;
  };

  std::string opened_by_;
  std::map<std::string, LendState, std::less<>> lent_to_;
  // Debugger clients attached to the tab, per extension.
  std::map<std::string, ClientCount, std::less<>> clients_;
  bool stopped_ = false;
  bool driven_ = false;
};

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_AGENT_GRANT_H_
