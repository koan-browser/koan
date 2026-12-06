// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_CONTAINERS_KOAN_AGENT_PROCESSES_H_
#define KOAN_BROWSER_CONTAINERS_KOAN_AGENT_PROCESSES_H_

#include <cstdint>

// Agent tabs with renderer processes of their own (#760, tracker #742,
// .agent/notes/upstream/real-profiles.md "Agent tabs in a real profile").
//
// An agent's tab in one of the user's real profiles P (a task the user let
// work in P, AgentMode::kProfile in koan_agent_containers.h) shares P's
// storage with the user's own tabs of P, as an agent's tab in the user's own
// partition does with theirs. What a container decides per process (no
// extension in an agent's renderer, koan_agent_access.h's
// BlocksAgentProcess()) needs a process that only the agent's pages use, so
// such a tab's BrowsingInstances are marked here and content keeps them
// apart:
// - a marked BrowsingInstance gets only processes made for one marked with
//   the same group, and any other only processes made for an unmarked one
//   (RenderProcessHostImpl::IsSuitableHost(), which every reuse goes
//   through), and never the spare (made, and given the profile's
//   extensions, before anyone uses it). The group is what was decided for
//   the tab when it was made (with or without the profile's extensions,
//   koan_container_partition.h), so a tab made after the user changes
//   "What agents can use" never gets a process started under the old
//   choice;
// - a process made for a marked BrowsingInstance is marked when it is made,
//   before it starts (RendererStartupHelper decides then);
// - the mark follows the tab: into a new BrowsingInstance a frame of it
//   navigates to (RenderFrameHostManager: a cross-site navigation, COOP),
//   a window it opens without an opener (WebContentsImpl::CreateNewWindow())
//   and the tabs its links open (koan::SiteInstanceForNewTab()). A tab with
//   an opener is in its opener's BrowsingInstance already.
//
// - its pages and workers use no service worker and no shared worker while
//   they run without the profile's extensions (#798; below).
//
// Ids, not content's types: //content/browser calls this, and it depends on
// //base only. Nothing is ever unmarked: BrowsingInstance and process ids
// are never reused. UI thread only.
namespace koan::containers {

// The groups koan_container_partition.h's CreateAgentProcessSiteInstance()
// marks a tab with: whether its processes get the profile's extensions.
inline constexpr int kAgentGroupWithExtensions = 1;
inline constexpr int kAgentGroupWithoutExtensions = 2;

// Marks the BrowsingInstance `browsing_instance` (BrowsingInstanceId) as an
// agent tab's that gets processes of its own, in `group` (> 0; 0 does
// nothing). Before any of its SiteInstances has a process: call it before
// the WebContents is made.
void MarkAgentBrowsingInstance(int32_t browsing_instance, int group);
bool IsAgentBrowsingInstance(int32_t browsing_instance);
// The group of a marked BrowsingInstance or process; 0 for an unmarked one.
int AgentGroupOfBrowsingInstance(int32_t browsing_instance);
int AgentGroupOfProcess(int process);

// A new BrowsingInstance `to` made for a frame or window of `from`: marked
// with `from`'s group if `from` is marked.
void InheritAgentBrowsingInstance(int32_t from, int32_t to);

// A new renderer process `process` (RenderProcessHost::GetDeprecatedID()),
// made for a SiteInstance of `browsing_instance`: marked with its group if it
// is marked.
void NoteNewProcess(int process, int32_t browsing_instance);
bool IsAgentProcessId(int process);

// Whether the process `process` may host a SiteInstance of
// `browsing_instance`: both in the same group, or neither marked.
bool MayHostBrowsingInstance(int process, int32_t browsing_instance);

// Service workers and shared workers (#798). Each runs in a BrowsingInstance
// of its own, unmarked, and is the profile's: one per scope or name for every
// page of its origin, the user's tabs included. So it runs in the user's
// processes, where the profile's extensions see its requests (webRequest,
// declarativeNetRequest), and the fetches it makes for a page can't be told
// apart from the user's. The pages and dedicated workers (which run in their
// page's process) of an agent tab without the profile's extensions use none,
// as upstream's WebContents::PrivilegedParams disallow_service_worker_control
// and disallow_shared_workers do for a privileged WebContents, at the same
// places: a navigation of the tab skips service workers, its documents and
// workers are never controlled nor seen by Clients.matchAll(), they reach no
// registration (register(), getRegistration(s)()), and they connect to no
// shared worker. As in a browser that has none (Firefox's private windows
// long had none), pages load from the network.
//
// Whether the BrowsingInstance `browsing_instance`, or the renderer process
// `process`, is such a tab's.
bool DisallowsWorkersInBrowsingInstance(int32_t browsing_instance);
bool DisallowsWorkersInProcess(int process);

// The forms the hooks in //content/browser call with content's own types
// (a BrowsingInstanceId, a scoped_refptr<SiteInstanceImpl>), so the hunks
// stay one call.

// RenderFrameHostManager::ConvertToSiteInstance(): `instance`, a SiteInstance
// in a new BrowsingInstance for a frame whose SiteInstance's BrowsingInstance
// is `from`, after InheritAgentBrowsingInstance().
template <typename Id, typename Instance>
Instance InheritAgentProcesses(Id from, Instance instance) {
  InheritAgentBrowsingInstance(
      from.GetUnsafeValue(),
      instance->GetBrowsingInstanceId().GetUnsafeValue());
  return instance;
}

// WebContentsImpl::DoesWebContentsDisallowServiceWorkerControl(), asked when
// a navigation of `contents` starts, before it has a process: whether its
// primary main frame's BrowsingInstance (which the tab's frames share, or
// inherit the mark of) is such a tab's.
template <typename Contents>
bool DisallowsAgentWorkers(Contents* contents) {
  return contents &&
         DisallowsWorkersInBrowsingInstance(contents->GetPrimaryMainFrame()
                                                ->GetSiteInstance()
                                                ->GetBrowsingInstanceId()
                                                .GetUnsafeValue());
}

}  // namespace koan::containers

#endif  // KOAN_BROWSER_CONTAINERS_KOAN_AGENT_PROCESSES_H_
