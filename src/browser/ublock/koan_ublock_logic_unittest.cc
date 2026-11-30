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

// The ID #645's importer maps to is the one Chromium derives from Koan's key.
TEST(KoanUBlockLogicTest, IdComesFromKoansKey) {
  std::string key;
  ASSERT_TRUE(base::Base64Decode(kUBlockOriginPublicKey, &key));
  EXPECT_EQ(kUBlockOriginId, crx_file::id_util::GenerateId(key));
  EXPECT_NE(std::string(kUBlockOriginId), kUBlockOriginWebStoreId);
  EXPECT_NE(std::string(kUBlockOriginId), kUBlockOriginHeliumId);
}

}  // namespace
}  // namespace koan::ublock
