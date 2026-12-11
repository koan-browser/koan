// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_agent_grant.h"

#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace koan {
namespace {

constexpr char kAgent[] = "afeafocngkodbmaipcngoamamfmekgfo";
constexpr char kOther[] = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";

url::Origin Origin(const char* url) {
  return url::Origin::Create(GURL(url));
}

TEST(AgentGrantTest, LendTimeoutSwitchOnlyShortens) {
  EXPECT_EQ(LendTimeout(""), kLendTimeout);
  EXPECT_EQ(LendTimeout("not-a-number"), kLendTimeout);
  EXPECT_EQ(LendTimeout("-1"), kLendTimeout);
  EXPECT_EQ(LendTimeout("60000"), kLendTimeout);
  EXPECT_EQ(LendTimeout("120000"), kLendTimeout);
  EXPECT_EQ(LendTimeout("0"), base::Milliseconds(0));
  EXPECT_EQ(LendTimeout("1500"), base::Milliseconds(1500));
}

TEST(AgentGrantTest, TabShowsAgentDotRule) {
  // Nothing attached: no dot.
  EXPECT_FALSE(TabShowsAgentDot(/*has_extension_dot_client=*/false,
                                /*has_any_dot_host_attached=*/false,
                                /*has_user_devtools=*/false));
  // User's own DevTools alone: never shows the dot.
  EXPECT_FALSE(TabShowsAgentDot(/*has_extension_dot_client=*/false,
                                /*has_any_dot_host_attached=*/true,
                                /*has_user_devtools=*/true));
  // Remote client (no user DevTools): shows the dot.
  EXPECT_TRUE(TabShowsAgentDot(/*has_extension_dot_client=*/false,
                               /*has_any_dot_host_attached=*/true,
                               /*has_user_devtools=*/false));
  // Extension client alone: shows the dot.
  EXPECT_TRUE(TabShowsAgentDot(/*has_extension_dot_client=*/true,
                               /*has_any_dot_host_attached=*/true,
                               /*has_user_devtools=*/false));
  // Extension client while user's own DevTools is also open: still shows the
  // dot (matches the lend's "live while the dot shows" rule).
  EXPECT_TRUE(TabShowsAgentDot(/*has_extension_dot_client=*/true,
                               /*has_any_dot_host_attached=*/true,
                               /*has_user_devtools=*/true));
}

TEST(AgentGrantTest, AUserTabAllowsNoOne) {
  AgentGrant grant;
  EXPECT_FALSE(grant.HasGrant());
  EXPECT_FALSE(grant.Allows(kAgent, /*shows_dot=*/true));
  EXPECT_FALSE(grant.Allows(kAgent, /*shows_dot=*/false));
  EXPECT_FALSE(grant.marked());
}

TEST(AgentGrantTest, TheOpenerDrivesItsTabAndItIsNotRestored) {
  AgentGrant grant;
  grant.SetOpenedBy(kAgent);
  EXPECT_TRUE(grant.Allows(kAgent, /*shows_dot=*/true));
  EXPECT_TRUE(grant.Allows(kAgent, /*shows_dot=*/false));
  EXPECT_FALSE(grant.Allows(kOther, /*shows_dot=*/true));
  EXPECT_FALSE(grant.marked());  // Opened, not driven yet.
  EXPECT_TRUE(grant.Attached(kAgent, /*shows_dot=*/true));
  EXPECT_TRUE(grant.marked());
  EXPECT_FALSE(grant.Attached(kAgent, /*shows_dot=*/true));  // Marked once.
  // The opener's own tab is not a lease: detaching keeps it.
  EXPECT_FALSE(grant.Detached(kAgent, /*shows_dot=*/true));
  EXPECT_FALSE(grant.Detached(kAgent, /*shows_dot=*/true));
  EXPECT_TRUE(grant.Allows(kAgent, /*shows_dot=*/true));
  EXPECT_TRUE(grant.marked());
}

TEST(AgentGrantTest, AnotherExtensionDoesNotMarkTheTab) {
  AgentGrant grant;
  grant.SetOpenedBy(kAgent);
  grant.Lend(kOther, Origin("https://example.com/"));
  EXPECT_FALSE(grant.Attached(kOther, /*shows_dot=*/true));
  EXPECT_FALSE(grant.marked());
}

// A lend is one visible session: it ends when the extension lets go.
TEST(AgentGrantTest, ALendEndsWhenTheExtensionLetsGo) {
  AgentGrant grant;
  grant.Lend(kAgent, Origin("https://example.com/"));
  EXPECT_TRUE(grant.Allows(kAgent, /*shows_dot=*/true));
  EXPECT_TRUE(grant.HasGrant());
  EXPECT_TRUE(grant.HasUnusedLends());
  EXPECT_FALSE(grant.Attached(kAgent, /*shows_dot=*/true));
  EXPECT_FALSE(grant.HasUnusedLends());
  EXPECT_FALSE(grant.marked());  // A lent tab stays the user's for restore.
  EXPECT_FALSE(grant.Detached(kAgent, /*shows_dot=*/true));
  EXPECT_FALSE(grant.Allows(kAgent, /*shows_dot=*/true));
  EXPECT_FALSE(grant.HasGrant());
}

// An unused lend expires when the owner's 60-second timer fires; a live
// session does not.
TEST(AgentGrantTest, UnusedLendExpiresButLiveSessionStays) {
  AgentGrant grant;
  grant.Lend(kAgent, Origin("https://example.com/"));
  grant.Lend(kOther, Origin("https://example.com/"));
  grant.Attached(kAgent, /*shows_dot=*/true);
  EXPECT_TRUE(grant.HasUnusedLends());  // kOther has not attached.

  grant.EndUnusedLends();
  EXPECT_FALSE(grant.HasUnusedLends());
  EXPECT_FALSE(grant.Allows(kOther, /*shows_dot=*/true));
  EXPECT_TRUE(grant.Allows(kAgent, /*shows_dot=*/true));
}

// Frame targets do not start or keep a lend alive; when the last dot-showing
// client goes, the owner is told to stop remaining frame clients.
TEST(AgentGrantTest, LendFollowsDotShowingClientsAgainstFrameClients) {
  AgentGrant grant;
  grant.Lend(kAgent, Origin("https://example.com/"));
  EXPECT_FALSE(grant.Allows(kAgent, /*shows_dot=*/false));

  grant.Attached(kAgent, /*shows_dot=*/true);  // Page host.
  EXPECT_TRUE(grant.Allows(kAgent, /*shows_dot=*/false));
  grant.Attached(kAgent, /*shows_dot=*/false);  // Frame host.

  // Detaching a frame client leaves the session alive.
  EXPECT_FALSE(grant.Detached(kAgent, /*shows_dot=*/false));
  EXPECT_TRUE(grant.Allows(kAgent, /*shows_dot=*/true));

  // Re-attach a frame client, then drop the page client: the lend ends and
  // Detached() returns true so the owner stops the leftover frame client.
  grant.Attached(kAgent, /*shows_dot=*/false);
  EXPECT_TRUE(grant.Detached(kAgent, /*shows_dot=*/true));
  EXPECT_FALSE(grant.Allows(kAgent, /*shows_dot=*/true));
  EXPECT_FALSE(grant.Allows(kAgent, /*shows_dot=*/false));
}

TEST(AgentGrantTest, TwoDotClientsKeepLendUntilBothGo) {
  AgentGrant grant;
  grant.Lend(kAgent, Origin("https://example.com/"));
  grant.Attached(kAgent, /*shows_dot=*/true);  // Page host.
  grant.Attached(kAgent, /*shows_dot=*/true);  // Tab host.
  EXPECT_FALSE(grant.Detached(kAgent, /*shows_dot=*/true));
  EXPECT_TRUE(grant.Allows(kAgent, /*shows_dot=*/true));
  EXPECT_FALSE(grant.Detached(kAgent, /*shows_dot=*/true));
  EXPECT_FALSE(grant.Allows(kAgent, /*shows_dot=*/true));
}

TEST(AgentGrantTest, ALendIsPerExtension) {
  AgentGrant grant;
  grant.Lend(kAgent, Origin("https://example.com/"));
  grant.Lend(kOther, Origin("https://example.com/"));
  grant.Attached(kOther, /*shows_dot=*/true);
  grant.Detached(kOther, /*shows_dot=*/true);
  EXPECT_FALSE(grant.Allows(kOther, /*shows_dot=*/true));
  EXPECT_TRUE(grant.Allows(kAgent, /*shows_dot=*/true));
}

// An unused lend compares origins (subdomains and ports are different
// origins, unlike SchemefulSite); a live session continues across origins.
TEST(AgentGrantTest, UnusedLendComparesOriginAndLiveSessionContinues) {
  AgentGrant grant;
  grant.Lend(kAgent, Origin("https://mail.example.com/inbox"));
  grant.Committed(Origin("https://mail.example.com/sent"));
  EXPECT_TRUE(grant.Allows(kAgent, /*shows_dot=*/true));

  // Same site, different subdomain: ends an unused lend.
  grant.Committed(Origin("https://accounts.example.com/login"));
  EXPECT_FALSE(grant.Allows(kAgent, /*shows_dot=*/true));

  // Same host, different port: ends an unused lend.
  grant.Lend(kAgent, Origin("http://localhost:3000/"));
  grant.Committed(Origin("http://localhost:4000/"));
  EXPECT_FALSE(grant.Allows(kAgent, /*shows_dot=*/true));

  // Opaque origin: ends on the next commit.
  grant.Lend(kAgent, url::Origin());
  grant.Committed(url::Origin());
  EXPECT_FALSE(grant.Allows(kAgent, /*shows_dot=*/true));

  // Live session: continues across origins while the dot shows.
  grant.Lend(kAgent, Origin("https://shop.example.com/"));
  grant.Attached(kAgent, /*shows_dot=*/true);
  grant.Committed(Origin("https://pay.other.example/checkout"));
  EXPECT_TRUE(grant.Allows(kAgent, /*shows_dot=*/true));
}

TEST(AgentGrantTest, EndLendsClearsOnlyLends) {
  AgentGrant grant;
  grant.SetOpenedBy(kOther);
  grant.Lend(kAgent, Origin("https://example.com/"));
  EXPECT_EQ(grant.EndLends(), std::vector<std::string>{kAgent});
  EXPECT_FALSE(grant.Allows(kAgent, /*shows_dot=*/true));
  EXPECT_TRUE(grant.Allows(kOther, /*shows_dot=*/true));
}

// Stop gives the tab back to the user for restore too.
TEST(AgentGrantTest, StopMakesTheTabTheUsersForRestore) {
  AgentGrant grant;
  grant.SetOpenedBy(kAgent);
  grant.Attached(kAgent, /*shows_dot=*/true);
  ASSERT_TRUE(grant.marked());
  grant.Stop();
  EXPECT_FALSE(grant.marked());
  EXPECT_FALSE(grant.Allows(kAgent, /*shows_dot=*/true));
  EXPECT_FALSE(grant.HasGrant());
  // Lent back to the opener later: a lent tab, still the user's.
  grant.Lend(kAgent, Origin("https://example.com/"));
  EXPECT_TRUE(grant.Allows(kAgent, /*shows_dot=*/true));
  EXPECT_FALSE(grant.Attached(kAgent, /*shows_dot=*/true));
  EXPECT_FALSE(grant.marked());
}

TEST(AgentGrantTest, StopEndsLends) {
  AgentGrant grant;
  grant.Lend(kAgent, Origin("https://example.com/"));
  grant.Stop();
  EXPECT_FALSE(grant.Allows(kAgent, /*shows_dot=*/true));
}

// A discard keeps the opener's ownership and mark, and ends lends.
TEST(AgentGrantTest, DiscardKeepsOwnershipAndEndsLends) {
  AgentGrant grant;
  grant.SetOpenedBy(kAgent);
  grant.Attached(kAgent, /*shows_dot=*/true);
  grant.Lend(kOther, Origin("https://example.com/"));
  grant.Attached(kOther, /*shows_dot=*/true);

  EXPECT_EQ(grant.EndLends(), std::vector<std::string>{kOther});
  AgentGrant copy = grant;
  copy.ForgetClients();
  EXPECT_TRUE(copy.Allows(kAgent, /*shows_dot=*/true));
  EXPECT_TRUE(copy.marked());
  EXPECT_FALSE(copy.Allows(kOther, /*shows_dot=*/true));
  // Old clients detaching against the new contents' copy are ignored.
  EXPECT_FALSE(copy.Detached(kAgent, /*shows_dot=*/true));
  EXPECT_FALSE(copy.Detached(kOther, /*shows_dot=*/true));
  EXPECT_TRUE(copy.Allows(kAgent, /*shows_dot=*/true));
}

TEST(AgentGrantTest, HoldersAreWhoMayAttach) {
  AgentGrant grant;
  grant.SetOpenedBy(kAgent);
  grant.Lend(kOther, Origin("https://example.com/"));
  EXPECT_EQ(grant.Holders(),
            (std::set<std::string, std::less<>>{kAgent, kOther}));
  grant.Stop();
  EXPECT_TRUE(grant.Holders().empty());
}

}  // namespace
}  // namespace koan
