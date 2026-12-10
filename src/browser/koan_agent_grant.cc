// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_agent_grant.h"

#include <cstdint>

#include "base/strings/string_number_conversions.h"

namespace koan {

base::TimeDelta LendTimeout(std::string_view switch_value) {
  int64_t ms = 0;
  if (!base::StringToInt64(switch_value, &ms) || ms < 0 ||
      base::Milliseconds(ms) >= kLendTimeout) {
    return kLendTimeout;
  }
  return base::Milliseconds(ms);
}

bool TabShowsAgentDot(bool has_extension_dot_client,
                      bool has_any_dot_host_attached,
                      bool has_user_devtools) {
  return has_extension_dot_client ||
         (has_any_dot_host_attached && !has_user_devtools);
}

AgentGrant::AgentGrant() = default;
AgentGrant::AgentGrant(const AgentGrant&) = default;
AgentGrant& AgentGrant::operator=(const AgentGrant&) = default;
AgentGrant::~AgentGrant() = default;

bool AgentGrant::Allows(std::string_view extension_id, bool shows_dot) const {
  if (!stopped_ && !opened_by_.empty() && opened_by_ == extension_id) {
    return true;
  }
  if (!lent_to_.contains(extension_id)) {
    return false;
  }
  if (shows_dot) {
    return true;
  }
  auto count = clients_.find(extension_id);
  return count != clients_.end() && count->second.dot > 0;
}

bool AgentGrant::HasGrant() const {
  return !lent_to_.empty() || (!stopped_ && !opened_by_.empty());
}

std::set<std::string, std::less<>> AgentGrant::Holders() const {
  std::set<std::string, std::less<>> holders;
  for (const auto& [extension_id, lend] : lent_to_) {
    holders.insert(extension_id);
  }
  if (!stopped_ && !opened_by_.empty()) {
    holders.insert(opened_by_);
  }
  return holders;
}

bool AgentGrant::HasUnusedLends() const {
  for (const auto& [extension_id, lend] : lent_to_) {
    if (!lend.used) {
      return true;
    }
  }
  return false;
}

void AgentGrant::SetOpenedBy(std::string_view extension_id) {
  opened_by_ = std::string(extension_id);
}

void AgentGrant::Lend(std::string_view extension_id,
                      const url::Origin& origin) {
  lent_to_.insert_or_assign(std::string(extension_id), LendState{origin});
}

void AgentGrant::EndUnusedLends() {
  std::erase_if(lent_to_, [](const auto& entry) { return !entry.second.used; });
}

void AgentGrant::Committed(const url::Origin& origin) {
  // Opaque origins (about:blank, data:) equal only themselves, so a lend
  // made on one ends at the next commit.
  std::erase_if(lent_to_, [&origin](const auto& entry) {
    return !entry.second.used && entry.second.origin != origin;
  });
}

std::vector<std::string> AgentGrant::EndLends() {
  std::vector<std::string> ended;
  for (const auto& [extension_id, lend] : lent_to_) {
    ended.push_back(extension_id);
  }
  lent_to_.clear();
  return ended;
}

void AgentGrant::ForgetClients() {
  clients_.clear();
}

void AgentGrant::Stop() {
  stopped_ = true;
  lent_to_.clear();
}

bool AgentGrant::Attached(std::string_view extension_id, bool shows_dot) {
  ClientCount& count = clients_[std::string(extension_id)];
  ++(shows_dot ? count.dot : count.other);
  if (shows_dot) {
    if (auto lend = lent_to_.find(extension_id); lend != lent_to_.end()) {
      lend->second.used = true;
    }
  }
  if (driven_ || stopped_ || opened_by_.empty() || opened_by_ != extension_id) {
    return false;
  }
  driven_ = true;
  return true;
}

bool AgentGrant::Detached(std::string_view extension_id, bool shows_dot) {
  auto it = clients_.find(extension_id);
  if (it == clients_.end()) {
    return false;  // Forgotten (a discard), or never counted.
  }
  int& n = shows_dot ? it->second.dot : it->second.other;
  if (n > 0) {
    --n;
  }
  const ClientCount count = it->second;
  if (count.dot == 0 && count.other == 0) {
    clients_.erase(it);
  }
  if (count.dot > 0) {
    return false;
  }
  auto lend = lent_to_.find(extension_id);
  if (lend == lent_to_.end() || !lend->second.used) {
    return false;
  }
  lent_to_.erase(lend);
  return count.other > 0;
}

}  // namespace koan
