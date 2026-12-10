// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_agent_grant.h"

namespace koan {

AgentGrant::AgentGrant() = default;
AgentGrant::AgentGrant(const AgentGrant&) = default;
AgentGrant& AgentGrant::operator=(const AgentGrant&) = default;
AgentGrant::~AgentGrant() = default;

bool AgentGrant::Allows(std::string_view extension_id) const {
  return lent_to_.contains(extension_id) ||
         (!stopped_ && !opened_by_.empty() && opened_by_ == extension_id);
}

bool AgentGrant::HasGrant() const {
  return !lent_to_.empty() || (!stopped_ && !opened_by_.empty());
}

std::set<std::string, std::less<>> AgentGrant::Holders() const {
  std::set<std::string, std::less<>> holders = lent_to_;
  if (!stopped_ && !opened_by_.empty()) {
    holders.insert(opened_by_);
  }
  return holders;
}

void AgentGrant::SetOpenedBy(std::string_view extension_id) {
  opened_by_ = std::string(extension_id);
}

void AgentGrant::Lend(std::string_view extension_id) {
  lent_to_.insert(std::string(extension_id));
}

void AgentGrant::EndLends() {
  lent_to_.clear();
}

void AgentGrant::Stop() {
  stopped_ = true;
  lent_to_.clear();
}

bool AgentGrant::Attached(std::string_view extension_id) {
  ++clients_[std::string(extension_id)];
  if (driven_ || stopped_ || opened_by_.empty() || opened_by_ != extension_id) {
    return false;
  }
  driven_ = true;
  return true;
}

void AgentGrant::Detached(std::string_view extension_id) {
  auto it = clients_.find(extension_id);
  if (it != clients_.end() && --it->second > 0) {
    return;
  }
  if (it != clients_.end()) {
    clients_.erase(it);
  }
  if (auto lent = lent_to_.find(extension_id); lent != lent_to_.end()) {
    lent_to_.erase(lent);
  }
}

}  // namespace koan
