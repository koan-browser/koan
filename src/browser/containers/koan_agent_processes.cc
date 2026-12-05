// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/containers/koan_agent_processes.h"

#include "base/containers/flat_set.h"
#include "base/no_destructor.h"

namespace koan::containers {

namespace {

base::flat_set<int32_t>& BrowsingInstances() {
  static base::NoDestructor<base::flat_set<int32_t>> instances;
  return *instances;
}

base::flat_set<int>& Processes() {
  static base::NoDestructor<base::flat_set<int>> processes;
  return *processes;
}

}  // namespace

void MarkAgentBrowsingInstance(int32_t browsing_instance) {
  BrowsingInstances().insert(browsing_instance);
}

bool IsAgentBrowsingInstance(int32_t browsing_instance) {
  return BrowsingInstances().contains(browsing_instance);
}

void InheritAgentBrowsingInstance(int32_t from, int32_t to) {
  if (IsAgentBrowsingInstance(from)) {
    MarkAgentBrowsingInstance(to);
  }
}

void NoteNewProcess(int process, int32_t browsing_instance) {
  if (IsAgentBrowsingInstance(browsing_instance)) {
    Processes().insert(process);
  }
}

bool IsAgentProcessId(int process) {
  return Processes().contains(process);
}

bool MayHostBrowsingInstance(int process, int32_t browsing_instance) {
  return IsAgentProcessId(process) ==
         IsAgentBrowsingInstance(browsing_instance);
}

}  // namespace koan::containers
