// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/containers/koan_agent_processes.h"

#include "base/containers/flat_map.h"
#include "base/no_destructor.h"

namespace koan::containers {

namespace {

// BrowsingInstance id -> group.
base::flat_map<int32_t, int>& BrowsingInstances() {
  static base::NoDestructor<base::flat_map<int32_t, int>> instances;
  return *instances;
}

// Process id -> group.
base::flat_map<int, int>& Processes() {
  static base::NoDestructor<base::flat_map<int, int>> processes;
  return *processes;
}

}  // namespace

void MarkAgentBrowsingInstance(int32_t browsing_instance, int group) {
  if (group > 0) {
    BrowsingInstances().insert_or_assign(browsing_instance, group);
  }
}

bool IsAgentBrowsingInstance(int32_t browsing_instance) {
  return AgentGroupOfBrowsingInstance(browsing_instance) > 0;
}

int AgentGroupOfBrowsingInstance(int32_t browsing_instance) {
  const auto it = BrowsingInstances().find(browsing_instance);
  return it == BrowsingInstances().end() ? 0 : it->second;
}

int AgentGroupOfProcess(int process) {
  const auto it = Processes().find(process);
  return it == Processes().end() ? 0 : it->second;
}

void InheritAgentBrowsingInstance(int32_t from, int32_t to) {
  MarkAgentBrowsingInstance(to, AgentGroupOfBrowsingInstance(from));
}

void NoteNewProcess(int process, int32_t browsing_instance) {
  if (const int group = AgentGroupOfBrowsingInstance(browsing_instance)) {
    Processes().insert_or_assign(process, group);
  }
}

bool IsAgentProcessId(int process) {
  return AgentGroupOfProcess(process) > 0;
}

bool DisallowsWorkersInBrowsingInstance(int32_t browsing_instance) {
  return AgentGroupOfBrowsingInstance(browsing_instance) ==
         kAgentGroupWithoutExtensions;
}

bool DisallowsWorkersInProcess(int process) {
  return AgentGroupOfProcess(process) == kAgentGroupWithoutExtensions;
}

bool MayHostBrowsingInstance(int process, int32_t browsing_instance) {
  return AgentGroupOfProcess(process) ==
         AgentGroupOfBrowsingInstance(browsing_instance);
}

}  // namespace koan::containers
