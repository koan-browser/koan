// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/updates/koan_update_source.h"

#include <string>

#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/path_service.h"
#include "koan/browser/updates/koan_update_install_logic.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::updates {
namespace {

// koan_update_logic_unittest.cc's throwaway keys.
constexpr char kTestPublicKey[] =
    "KHTqhiTgjgu4WJI00c593Nn+Y2HFfnM/dKBsVh/jpLI=";
constexpr char kNightlyTestPublicKey[] =
    "GqinIJ8GBcfo7X6ziRZeZOVf2axm5k6eCZWlA6uVdfE=";

base::CommandLine WithSwitches() {
  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  command_line.AppendSwitchASCII(kManifestUrlSwitch,
                                 "http://127.0.0.1:8000/koan-update.json");
  command_line.AppendSwitchASCII(kPublicKeySwitch, kTestPublicKey);
  command_line.AppendSwitchASCII(
      kNightlyManifestUrlSwitch,
      "http://127.0.0.1:8000/koan-update-nightly.json");
  command_line.AppendSwitchASCII(kNightlyPublicKeySwitch,
                                 kNightlyTestPublicKey);
  command_line.AppendSwitchASCII(kDownloadUrlSwitch,
                                 "http://127.0.0.1:8000/Koan-99.0.0-arm64.dmg");
  command_line.AppendSwitchASCII(kCodeRequirementSwitch,
                                 "certificate leaf = H\"0123\"");
  command_line.AppendSwitchASCII(kNightlyCodeRequirementSwitch,
                                 "certificate leaf = H\"4567\"");
  command_line.AppendSwitchASCII(kRepoWaitSwitch, "90");
  return command_line;
}

TEST(KoanUpdateSourceTest, BuildsTheReleaseAndNightlyKeysIn) {
  base::FilePath root;
  ASSERT_TRUE(base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &root));
  std::string text;
  ASSERT_TRUE(base::ReadFileToString(
      root.AppendASCII("koan/browser/updates/koan_update_public_key.txt"),
      &text));
  EXPECT_EQ(BuiltInPublicKey(), ParsePublicKey(text));

  std::string nightly_text;
  ASSERT_TRUE(base::ReadFileToString(
      root.AppendASCII(
          "koan/browser/updates/koan_update_nightly_public_key.txt"),
      &nightly_text));
  EXPECT_EQ(BuiltInNightlyPublicKey(), ParsePublicKey(nightly_text));
  EXPECT_NE(BuiltInPublicKey(), BuiltInNightlyPublicKey());
}

TEST(KoanUpdateSourceTest, TrustsOnlyTheReleasesByDefault) {
  const UpdateSource source =
      GetUpdateSource(base::CommandLine(base::CommandLine::NO_PROGRAM));
  EXPECT_EQ(source.manifest_url, GURL(kManifestUrl));
  EXPECT_EQ(source.public_key, BuiltInPublicKey());
  if (const std::optional<std::string_view> platform = CurrentPlatform()) {
    EXPECT_EQ(source.nightly_manifest_url, NightlyManifestUrl(*platform));
  } else {
    EXPECT_TRUE(source.nightly_manifest_url.is_empty());
  }
  EXPECT_EQ(source.nightly_public_key, BuiltInNightlyPublicKey());
  EXPECT_TRUE(source.download_url.is_empty());
  EXPECT_EQ(source.code_requirement, ReleaseCodeRequirement());
  EXPECT_EQ(source.nightly_code_requirement, NightlyCodeRequirement());
  EXPECT_EQ(source.CodeRequirementFor(UpdateChannel::kRelease),
            ReleaseCodeRequirement());
  EXPECT_EQ(source.CodeRequirementFor(UpdateChannel::kNightly),
            NightlyCodeRequirement());
  EXPECT_FALSE(source.repo_wait);
  EXPECT_FALSE(source.overridden);
}

TEST(KoanUpdateSourceTest, TestSwitchesNeedTheTestHooksBuild) {
  const UpdateSource source = GetUpdateSource(WithSwitches());
  if (!UpdateTestHooksBuilt()) {
    // What people install: the switches do nothing.
    EXPECT_EQ(source.manifest_url, GURL(kManifestUrl));
    EXPECT_EQ(source.public_key, BuiltInPublicKey());
    EXPECT_EQ(source.nightly_public_key, BuiltInNightlyPublicKey());
    EXPECT_TRUE(source.download_url.is_empty());
    EXPECT_EQ(source.code_requirement, ReleaseCodeRequirement());
    EXPECT_EQ(source.nightly_code_requirement, NightlyCodeRequirement());
    EXPECT_FALSE(source.repo_wait);
    EXPECT_FALSE(source.overridden);
    return;
  }
  EXPECT_EQ(source.manifest_url.spec(),
            "http://127.0.0.1:8000/koan-update.json");
  EXPECT_EQ(source.public_key, ParsePublicKey(kTestPublicKey));
  EXPECT_EQ(source.nightly_manifest_url.spec(),
            "http://127.0.0.1:8000/koan-update-nightly.json");
  EXPECT_EQ(source.nightly_public_key, ParsePublicKey(kNightlyTestPublicKey));
  EXPECT_EQ(source.download_url.spec(),
            "http://127.0.0.1:8000/Koan-99.0.0-arm64.dmg");
  EXPECT_EQ(source.code_requirement, "=certificate leaf = H\"0123\"");
  EXPECT_EQ(source.nightly_code_requirement, "=certificate leaf = H\"4567\"");
  EXPECT_EQ(source.CodeRequirementFor(UpdateChannel::kRelease),
            "=certificate leaf = H\"0123\"");
  EXPECT_EQ(source.CodeRequirementFor(UpdateChannel::kNightly),
            "=certificate leaf = H\"4567\"");
  EXPECT_EQ(source.repo_wait, base::Seconds(90));
  EXPECT_TRUE(source.overridden);

  // Overriding only the release code requirement leaves nightly at default.
  base::CommandLine release_only(base::CommandLine::NO_PROGRAM);
  release_only.AppendSwitchASCII(kCodeRequirementSwitch,
                                 "certificate leaf = H\"0123\"");
  const UpdateSource partial = GetUpdateSource(release_only);
  EXPECT_EQ(partial.code_requirement, "=certificate leaf = H\"0123\"");
  EXPECT_EQ(partial.nightly_code_requirement, NightlyCodeRequirement());
}

TEST(KoanUpdateSourceTest, BadTestSwitchesKeepTheReleases) {
  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  command_line.AppendSwitchASCII(kManifestUrlSwitch, "file:///tmp/x.json");
  command_line.AppendSwitchASCII(kPublicKeySwitch, "AAAA");
  command_line.AppendSwitchASCII(kNightlyManifestUrlSwitch,
                                 "file:///tmp/n.json");
  command_line.AppendSwitchASCII(kNightlyPublicKeySwitch, "BBBB");
  command_line.AppendSwitchASCII(kDownloadUrlSwitch, "ftp://127.0.0.1/x.dmg");
  command_line.AppendSwitchASCII(kCodeRequirementSwitch, "=anchor apple");
  command_line.AppendSwitchASCII(kNightlyCodeRequirementSwitch,
                                 "=anchor apple");
  command_line.AppendSwitchASCII(kRepoWaitSwitch, "0");
  const UpdateSource source = GetUpdateSource(command_line);
  EXPECT_EQ(source.manifest_url, GURL(kManifestUrl));
  EXPECT_EQ(source.public_key, BuiltInPublicKey());
  if (const std::optional<std::string_view> platform = CurrentPlatform()) {
    EXPECT_EQ(source.nightly_manifest_url, NightlyManifestUrl(*platform));
  }
  EXPECT_EQ(source.nightly_public_key, BuiltInNightlyPublicKey());
  EXPECT_TRUE(source.download_url.is_empty());
  EXPECT_EQ(source.code_requirement, ReleaseCodeRequirement());
  EXPECT_EQ(source.nightly_code_requirement, NightlyCodeRequirement());
  EXPECT_FALSE(source.repo_wait);
  EXPECT_FALSE(source.overridden);
}

}  // namespace
}  // namespace koan::updates
