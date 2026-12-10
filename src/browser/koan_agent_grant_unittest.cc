// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_agent_grant.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace koan {
namespace {

constexpr char kAgent[] = "afeafocngkodbmaipcngoamamfmekgfo";
constexpr char kOther[] = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";

TEST(AgentGrantTest, AUserTabAllowsNoOne) {
  AgentGrant grant;
  EXPECT_FALSE(grant.HasGrant());
  EXPECT_FALSE(grant.Allows(kAgent));
  EXPECT_FALSE(grant.marked());
}

TEST(AgentGrantTest, TheOpenerDrivesItsTabAndItIsNotRestored) {
  AgentGrant grant;
  grant.SetOpenedBy(kAgent);
  EXPECT_TRUE(grant.Allows(kAgent));
  EXPECT_FALSE(grant.Allows(kOther));
  EXPECT_FALSE(grant.marked());  // Opened, not driven yet.
  EXPECT_TRUE(grant.Attached(kAgent));
  EXPECT_TRUE(grant.marked());
  EXPECT_FALSE(grant.Attached(kAgent));  // Marked once.
  // The opener's own tab is not a lease: detaching keeps it.
  grant.Detached(kAgent);
  grant.Detached(kAgent);
  EXPECT_TRUE(grant.Allows(kAgent));
  EXPECT_TRUE(grant.marked());
}

TEST(AgentGrantTest, AnotherExtensionDoesNotMarkTheTab) {
  AgentGrant grant;
  grant.SetOpenedBy(kAgent);
  grant.Lend(kOther);
  EXPECT_FALSE(grant.Attached(kOther));
  EXPECT_FALSE(grant.marked());
}

// Review finding 1: a lend ended only with Stop.
TEST(AgentGrantTest, ALendEndsWhenTheExtensionLetsGo) {
  AgentGrant grant;
  grant.Lend(kAgent);
  EXPECT_TRUE(grant.Allows(kAgent));
  EXPECT_TRUE(grant.HasGrant());
  EXPECT_FALSE(grant.Attached(kAgent));
  EXPECT_FALSE(grant.marked());  // A lent tab stays the user's for restore.
  grant.Detached(kAgent);
  EXPECT_FALSE(grant.Allows(kAgent));
  EXPECT_FALSE(grant.HasGrant());
}

TEST(AgentGrantTest, ALendEndsWithTheExtensionsLastClient) {
  AgentGrant grant;
  grant.Lend(kAgent);
  grant.Attached(kAgent);  // The page.
  grant.Attached(kAgent);  // A frame of it, by target id.
  grant.Detached(kAgent);
  EXPECT_TRUE(grant.Allows(kAgent));
  grant.Detached(kAgent);
  EXPECT_FALSE(grant.Allows(kAgent));
}

TEST(AgentGrantTest, ALendIsPerExtension) {
  AgentGrant grant;
  grant.Lend(kAgent);
  grant.Lend(kOther);
  grant.Attached(kOther);
  grant.Detached(kOther);
  EXPECT_FALSE(grant.Allows(kOther));
  EXPECT_TRUE(grant.Allows(kAgent));
}

TEST(AgentGrantTest, ALendEndsOnAnotherSite) {
  AgentGrant grant;
  grant.SetOpenedBy(kOther);
  grant.Lend(kAgent);
  grant.EndLends();
  EXPECT_FALSE(grant.Allows(kAgent));
  EXPECT_TRUE(grant.Allows(kOther));  // Not the opener's.
}

// Review finding 2: Stop kept the restore mark.
TEST(AgentGrantTest, StopMakesTheTabTheUsersForRestore) {
  AgentGrant grant;
  grant.SetOpenedBy(kAgent);
  grant.Attached(kAgent);
  ASSERT_TRUE(grant.marked());
  grant.Stop();
  EXPECT_FALSE(grant.marked());
  EXPECT_FALSE(grant.Allows(kAgent));
  EXPECT_FALSE(grant.HasGrant());
  // Lent back to the opener later: a lent tab, still the user's.
  grant.Lend(kAgent);
  EXPECT_TRUE(grant.Allows(kAgent));
  EXPECT_FALSE(grant.Attached(kAgent));
  EXPECT_FALSE(grant.marked());
}

TEST(AgentGrantTest, StopEndsLends) {
  AgentGrant grant;
  grant.Lend(kAgent);
  grant.Stop();
  EXPECT_FALSE(grant.Allows(kAgent));
}

// Review finding 3: a discard lost the grant and the mark. The new contents
// gets a copy; the old contents' clients then detach from the copy.
TEST(AgentGrantTest, ACopyKeepsOwnershipMarkAndClients) {
  AgentGrant grant;
  grant.SetOpenedBy(kAgent);
  grant.Attached(kAgent);
  grant.Lend(kOther);
  grant.Attached(kOther);

  AgentGrant copy = grant;
  EXPECT_TRUE(copy.Allows(kAgent));
  EXPECT_TRUE(copy.marked());
  EXPECT_TRUE(copy.Allows(kOther));
  copy.Detached(kOther);  // The discard detached its client.
  EXPECT_FALSE(copy.Allows(kOther));
  copy.Detached(kAgent);
  EXPECT_TRUE(copy.Allows(kAgent));
}

TEST(AgentGrantTest, HoldersAreWhoMayAttach) {
  AgentGrant grant;
  grant.SetOpenedBy(kAgent);
  grant.Lend(kOther);
  EXPECT_EQ(grant.Holders(),
            (std::set<std::string, std::less<>>{kAgent, kOther}));
  grant.Stop();
  EXPECT_TRUE(grant.Holders().empty());
}

}  // namespace
}  // namespace koan
