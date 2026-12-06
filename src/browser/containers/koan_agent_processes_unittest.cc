// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/containers/koan_agent_processes.h"

#include <cstdint>

#include "testing/gtest/include/gtest/gtest.h"

namespace koan::containers {
namespace {

// Content's ids, as the hooks hand them over (BrowsingInstanceId,
// scoped_refptr<SiteInstanceImpl>).
struct FakeId {
  int32_t value;
  int32_t GetUnsafeValue() const { return value; }
};
struct FakeInstance {
  FakeId id;
  FakeId GetBrowsingInstanceId() const { return id; }
};
// A WebContentsImpl, as DisallowsAgentWorkers() reads it.
struct FakeFrame {
  FakeInstance instance;
  const FakeInstance* GetSiteInstance() const { return &instance; }
};
struct FakeContents {
  FakeFrame frame;
  const FakeFrame* GetPrimaryMainFrame() const { return &frame; }
};

// The registry is global and never forgets, so each test takes ids of its
// own.

TEST(AgentProcessesTest, OnlyMarkedBrowsingInstancesAreAgents) {
  EXPECT_FALSE(IsAgentBrowsingInstance(101));
  MarkAgentBrowsingInstance(101, 1);
  EXPECT_TRUE(IsAgentBrowsingInstance(101));
  EXPECT_FALSE(IsAgentBrowsingInstance(102));
}

// The mark follows a tab into a new BrowsingInstance (a cross-site
// navigation, a noopener window), and never into the user's.
TEST(AgentProcessesTest, NewBrowsingInstancesInherit) {
  MarkAgentBrowsingInstance(201, 1);
  InheritAgentBrowsingInstance(201, 202);
  EXPECT_TRUE(IsAgentBrowsingInstance(202));
  InheritAgentBrowsingInstance(203, 204);
  EXPECT_FALSE(IsAgentBrowsingInstance(204));

  FakeInstance next{{205}};
  const FakeInstance* returned = &next;
  EXPECT_EQ(InheritAgentProcesses(FakeId{202}, returned), &next);
  EXPECT_TRUE(IsAgentBrowsingInstance(205));
  FakeInstance user{{206}};
  InheritAgentProcesses(FakeId{204}, &user);
  EXPECT_FALSE(IsAgentBrowsingInstance(206));
}

// A process made for an agent tab is its; any other (the spare, the user's)
// isn't.
TEST(AgentProcessesTest, ProcessesMadeForAgentsAreAgents) {
  MarkAgentBrowsingInstance(301, 1);
  NoteNewProcess(3001, 301);
  NoteNewProcess(3002, 302);
  EXPECT_TRUE(IsAgentProcessId(3001));
  EXPECT_FALSE(IsAgentProcessId(3002));
  EXPECT_FALSE(IsAgentProcessId(3003));
}

// No process is ever shared between an agent's tab and anyone else's: an
// agent's BrowsingInstance may only use an agent's process, and the user's
// only the user's. Agents' tabs may share theirs (process reuse).
TEST(AgentProcessesTest, AgentsAndUsersNeverShareAProcess) {
  MarkAgentBrowsingInstance(401, 1);
  MarkAgentBrowsingInstance(402, 1);
  NoteNewProcess(4001, 401);
  NoteNewProcess(4002, 403);
  EXPECT_TRUE(MayHostBrowsingInstance(4001, 401));
  EXPECT_TRUE(MayHostBrowsingInstance(4001, 402));
  EXPECT_FALSE(MayHostBrowsingInstance(4001, 403));
  EXPECT_FALSE(MayHostBrowsingInstance(4002, 401));
  EXPECT_TRUE(MayHostBrowsingInstance(4002, 403));
  // A process made before any agent (the spare) is the user's.
  EXPECT_FALSE(MayHostBrowsingInstance(4999, 401));
  EXPECT_TRUE(MayHostBrowsingInstance(4999, 404));
}

// Agent tabs made under another choice (with or without the profile's
// extensions) never share a process either, and a new BrowsingInstance keeps
// its tab's group.
TEST(AgentProcessesTest, GroupsNeverShareAProcess) {
  MarkAgentBrowsingInstance(501, 1);
  MarkAgentBrowsingInstance(502, 2);
  MarkAgentBrowsingInstance(503, 0);
  EXPECT_FALSE(IsAgentBrowsingInstance(503));
  EXPECT_EQ(2, AgentGroupOfBrowsingInstance(502));
  NoteNewProcess(5001, 501);
  NoteNewProcess(5002, 502);
  EXPECT_EQ(1, AgentGroupOfProcess(5001));
  EXPECT_EQ(2, AgentGroupOfProcess(5002));
  EXPECT_FALSE(MayHostBrowsingInstance(5001, 502));
  EXPECT_FALSE(MayHostBrowsingInstance(5002, 501));
  InheritAgentBrowsingInstance(502, 504);
  EXPECT_EQ(2, AgentGroupOfBrowsingInstance(504));
  EXPECT_TRUE(MayHostBrowsingInstance(5002, 504));
  EXPECT_FALSE(MayHostBrowsingInstance(5001, 504));
}

// Only the pages and processes of an agent tab without the profile's
// extensions use no service or shared worker (#798): not those of one with
// them, nor the user's.
TEST(AgentProcessesTest, OnlyTabsWithoutExtensionsDisallowWorkers) {
  MarkAgentBrowsingInstance(601, kAgentGroupWithoutExtensions);
  MarkAgentBrowsingInstance(602, kAgentGroupWithExtensions);
  EXPECT_TRUE(DisallowsWorkersInBrowsingInstance(601));
  EXPECT_FALSE(DisallowsWorkersInBrowsingInstance(602));
  EXPECT_FALSE(DisallowsWorkersInBrowsingInstance(603));
  InheritAgentBrowsingInstance(601, 604);
  EXPECT_TRUE(DisallowsWorkersInBrowsingInstance(604));

  NoteNewProcess(6001, 601);
  NoteNewProcess(6002, 602);
  NoteNewProcess(6003, 603);
  EXPECT_TRUE(DisallowsWorkersInProcess(6001));
  EXPECT_FALSE(DisallowsWorkersInProcess(6002));
  EXPECT_FALSE(DisallowsWorkersInProcess(6003));
  EXPECT_FALSE(DisallowsWorkersInProcess(6999));

  const FakeContents without{{{{601}}}};
  const FakeContents with{{{{602}}}};
  const FakeContents user{{{{603}}}};
  EXPECT_TRUE(DisallowsAgentWorkers(&without));
  EXPECT_FALSE(DisallowsAgentWorkers(&with));
  EXPECT_FALSE(DisallowsAgentWorkers(&user));
  EXPECT_FALSE(
      DisallowsAgentWorkers(static_cast<const FakeContents*>(nullptr)));
}

}  // namespace
}  // namespace koan::containers
