// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ublock/koan_ublock_logic.h"

#include <optional>
#include <string>

#include "base/base64.h"
#include "base/version.h"
#include "components/crx_file/id_util.h"
#include "koan/browser/ublock/koan_ublock_ids.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::ublock {
namespace {

base::Version Bundled() {
  return base::Version("1.77.4");
}

TEST(KoanUBlockLogicTest, InstallsInANewProfile) {
  EXPECT_EQ(BundledAction::kInstall,
            DecideBundledAction(false, std::nullopt, Bundled()));
}

// The user removed it: no Koan start or update brings it back.
TEST(KoanUBlockLogicTest, NeverReinstallsAfterTheUserRemovedIt) {
  EXPECT_EQ(BundledAction::kNone,
            DecideBundledAction(true, std::nullopt, Bundled()));
  EXPECT_EQ(BundledAction::kNone,
            DecideBundledAction(true, std::nullopt, base::Version("9.0")));
}

TEST(KoanUBlockLogicTest, UpdatesAnOlderCopy) {
  EXPECT_EQ(BundledAction::kUpdate,
            DecideBundledAction(true, base::Version("1.77.2"), Bundled()));
  // One an import put in before Koan's first start in the profile.
  EXPECT_EQ(BundledAction::kUpdate,
            DecideBundledAction(false, base::Version("1.60.0"), Bundled()));
  // 1.77.10 is newer than 1.77.4: versions compare by number, not as text.
  EXPECT_EQ(BundledAction::kUpdate,
            DecideBundledAction(true, Bundled(), base::Version("1.77.10")));
}

TEST(KoanUBlockLogicTest, KeepsTheSameOrANewerCopy) {
  EXPECT_EQ(BundledAction::kNone,
            DecideBundledAction(true, Bundled(), Bundled()));
  EXPECT_EQ(BundledAction::kNone,
            DecideBundledAction(false, Bundled(), Bundled()));
  EXPECT_EQ(BundledAction::kNone,
            DecideBundledAction(true, base::Version("1.78.0"), Bundled()));
}

TEST(KoanUBlockLogicTest, DoesNothingWithoutAValidBundledVersion) {
  EXPECT_EQ(BundledAction::kNone,
            DecideBundledAction(false, std::nullopt, base::Version()));
  EXPECT_EQ(BundledAction::kNone,
            DecideBundledAction(true, base::Version("1.0"), base::Version()));
}

// The ID is the one Chromium derives from Koan's key (the old build's, so its
// profiles keep their copy).
TEST(KoanUBlockLogicTest, IdComesFromKoansKey) {
  std::string key;
  ASSERT_TRUE(base::Base64Decode(kUBlockOriginPublicKey, &key));
  EXPECT_EQ(kUBlockOriginId, crx_file::id_util::GenerateId(key));
}

using Step = StartupHold::Step;
using State = StartupHold::State;

TEST(KoanUBlockStartupHoldTest, HoldsUntilUBlockOriginIsReady) {
  StartupHold hold;
  EXPECT_TRUE(hold.holds());
  EXPECT_EQ(Step::kNone, hold.OnExtensionsReady(true));
  EXPECT_TRUE(hold.holds());
  EXPECT_EQ(Step::kReleaseReady, hold.OnReadyListener());
  EXPECT_EQ(State::kDone, hold.state());
  EXPECT_FALSE(hold.holds());
  EXPECT_FALSE(hold.watches());
  // Nothing after: no second release, the limit's timer is moot.
  EXPECT_EQ(Step::kNone, hold.OnReadyListener());
  EXPECT_EQ(Step::kNone, hold.OnTimeLimit());
  EXPECT_EQ(Step::kNone, hold.OnExtensionsReady(false));
}

// uBlock Origin's page can start before the extension system says it is
// ready (the profile was added late).
TEST(KoanUBlockStartupHoldTest, ReadyBeforeTheExtensionsAreLoaded) {
  StartupHold hold;
  EXPECT_EQ(Step::kReleaseReady, hold.OnReadyListener());
  EXPECT_EQ(Step::kNone, hold.OnExtensionsReady(true));
  EXPECT_EQ(State::kDone, hold.state());
}

TEST(KoanUBlockStartupHoldTest, NoHoldWithoutAnEnabledUBlockOrigin) {
  StartupHold hold;
  EXPECT_EQ(Step::kReleaseNoUBlock, hold.OnExtensionsReady(false));
  EXPECT_EQ(State::kDone, hold.state());
  EXPECT_FALSE(hold.watches());
  EXPECT_EQ(Step::kNone, hold.OnTimeLimit());
  EXPECT_EQ(Step::kNone, hold.OnReadyListener());
}

// Past the limit page loads go on unfiltered and are not held again, and a
// late ready is reported once.
TEST(KoanUBlockStartupHoldTest, ReleasesAtTheLimitAndReportsALateReady) {
  StartupHold hold;
  EXPECT_EQ(Step::kNone, hold.OnExtensionsReady(true));
  EXPECT_EQ(Step::kReleaseTimeLimit, hold.OnTimeLimit());
  EXPECT_EQ(State::kLate, hold.state());
  EXPECT_FALSE(hold.holds());
  EXPECT_TRUE(hold.watches());
  EXPECT_EQ(Step::kNone, hold.OnTimeLimit());
  EXPECT_EQ(Step::kNone, hold.OnExtensionsReady(true));
  EXPECT_FALSE(hold.holds());
  EXPECT_EQ(Step::kLateReady, hold.OnReadyListener());
  EXPECT_EQ(State::kDone, hold.state());
  EXPECT_FALSE(hold.watches());
  EXPECT_EQ(Step::kNone, hold.OnReadyListener());
}

// The limit passed before the extensions loaded, and there is no uBlock
// Origin: nothing can get ready, so the watch ends quietly.
TEST(KoanUBlockStartupHoldTest, StopsWatchingAfterTheLimitWithoutUBlock) {
  StartupHold hold;
  EXPECT_EQ(Step::kReleaseTimeLimit, hold.OnTimeLimit());
  EXPECT_EQ(Step::kStopWatching, hold.OnExtensionsReady(false));
  EXPECT_EQ(State::kDone, hold.state());
  EXPECT_FALSE(hold.watches());
  EXPECT_EQ(Step::kNone, hold.OnReadyListener());
}

TEST(KoanUBlockStartupHoldTest, OnlyUBlockOriginsRunningListenerCounts) {
  EXPECT_TRUE(IsReadyListener(kUBlockOriginId, false, true));
  // A registration kept from an earlier run says nothing about the filters.
  EXPECT_FALSE(IsReadyListener(kUBlockOriginId, true, true));
  // Another profile's copy.
  EXPECT_FALSE(IsReadyListener(kUBlockOriginId, false, false));
  // Another extension, the Web Store's uBlock Origin, or a listener of a
  // page or content script (no extension ID).
  EXPECT_FALSE(
      IsReadyListener("cjpalhdlnbpafiamejdnhcphjbkeiagm", false, true));
  EXPECT_FALSE(IsReadyListener("", false, true));
}

}  // namespace
}  // namespace koan::ublock
