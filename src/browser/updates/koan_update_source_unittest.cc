// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/updates/koan_update_source.h"

#include <optional>
#include <string>
#include <string_view>

#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/path_service.h"
#include "koan/browser/updates/buildflags.h"
#include "koan/browser/updates/koan_update_install_logic.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::updates {
namespace {

// koan_update_logic_unittest.cc's throwaway key.
constexpr char kTestPublicKey[] =
    "KHTqhiTgjgu4WJI00c593Nn+Y2HFfnM/dKBsVh/jpLI=";

base::CommandLine WithSwitches() {
  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  command_line.AppendSwitchASCII(kManifestUrlSwitch,
                                 "http://127.0.0.1:8000/koan-update.json");
  command_line.AppendSwitchASCII(kPublicKeySwitch, kTestPublicKey);
  command_line.AppendSwitchASCII(kDownloadUrlSwitch,
                                 "http://127.0.0.1:8000/Koan-99.0.0-arm64.dmg");
  command_line.AppendSwitchASCII(kCodeRequirementSwitch,
                                 "certificate leaf = H\"0123\"");
  command_line.AppendSwitchASCII(kRepoWaitSwitch, "90");
  return command_line;
}

TEST(KoanUpdateSourceTest, BuildsTheReleaseKeyIn) {
  base::FilePath root;
  ASSERT_TRUE(base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &root));
  std::string text;
  ASSERT_TRUE(base::ReadFileToString(
      root.AppendASCII("koan/browser/updates/koan_update_public_key.txt"),
      &text));
  EXPECT_EQ(BuiltInPublicKey(), ParsePublicKey(text));
}

TEST(KoanUpdateSourceTest, TrustsOnlyTheReleasesByDefault) {
  const UpdateSource source =
      GetUpdateSource(base::CommandLine(base::CommandLine::NO_PROGRAM));
  EXPECT_EQ(source.manifest_url, GURL(kManifestUrl));
  EXPECT_EQ(source.public_key, BuiltInPublicKey());
  EXPECT_TRUE(source.download_url.is_empty());
  EXPECT_EQ(source.code_requirement, ReleaseCodeRequirement());
  EXPECT_FALSE(source.repo_wait);
  EXPECT_FALSE(source.overridden);
}

TEST(KoanUpdateSourceTest, TrustsOnlyTheNightliesOnTheNightlyChannel) {
  const UpdateSource source =
      GetUpdateSource(base::CommandLine(base::CommandLine::NO_PROGRAM),
                      UpdateChannel::kNightly);
  EXPECT_EQ(source.channel, UpdateChannel::kNightly);
  if (const std::optional<std::string_view> platform = CurrentPlatform()) {
    EXPECT_EQ(source.manifest_url, NightlyManifestUrl(*platform));
  } else {
    EXPECT_TRUE(source.manifest_url.is_empty());
  }
  // The nightly key, once committed; never the release one.
  EXPECT_EQ(source.public_key, BuiltInNightlyPublicKey());
  EXPECT_NE(source.public_key, BuiltInPublicKey());
  EXPECT_EQ(IsChannelBuiltIn(UpdateChannel::kNightly),
            source.public_key.has_value());
  EXPECT_TRUE(IsChannelBuiltIn(UpdateChannel::kRelease));
  EXPECT_FALSE(source.overridden);
}

TEST(KoanUpdateSourceTest, NightlyKeyAndCertificateAreTheirOwn) {
  if (const std::optional<PublicKey> key = BuiltInNightlyPublicKey()) {
    EXPECT_NE(*key, BuiltInPublicKey());
  }
  const std::string nightly = NightlyCodeRequirement();
  EXPECT_NE(nightly, ReleaseCodeRequirement());
  if (!nightly.empty()) {
    EXPECT_TRUE(nightly.starts_with("=certificate leaf = H\""));
  }
}

TEST(KoanUpdateSourceTest, RequiresEachChannelsCertificate) {
  const UpdateSource source =
      GetUpdateSource(base::CommandLine(base::CommandLine::NO_PROGRAM));
  EXPECT_EQ(source.nightly_code_requirement, NightlyCodeRequirement());
  // By the version staged, whichever channel Koan follows: a release for
  // the release certificate, a nightly for the nightly one (empty: none
  // built in, so none staged).
  EXPECT_EQ(CodeRequirementFor(source, "0.0.4-alpha.2"),
            ReleaseCodeRequirement());
  EXPECT_EQ(CodeRequirementFor(source, "0.0.4-alpha.1.nightly.20261205012300"),
            NightlyCodeRequirement());
  const UpdateSource nightly_source =
      GetUpdateSource(base::CommandLine(base::CommandLine::NO_PROGRAM),
                      UpdateChannel::kNightly);
  EXPECT_EQ(CodeRequirementFor(nightly_source, "0.0.4"),
            ReleaseCodeRequirement());
}

TEST(KoanUpdateSourceTest, BuildChannel) {
#if BUILDFLAG(KOAN_NIGHTLY_BUILD)
  EXPECT_EQ(BuildChannel(), UpdateChannel::kNightly);
#else
  EXPECT_EQ(BuildChannel(), UpdateChannel::kRelease);
#endif
}

TEST(KoanUpdateSourceTest, TestSwitchesNeedTheTestHooksBuild) {
  const UpdateSource source = GetUpdateSource(WithSwitches());
  if (!UpdateTestHooksBuilt()) {
    // What people install: the switches do nothing.
    EXPECT_EQ(source.manifest_url, GURL(kManifestUrl));
    EXPECT_EQ(source.public_key, BuiltInPublicKey());
    EXPECT_TRUE(source.download_url.is_empty());
    EXPECT_EQ(source.code_requirement, ReleaseCodeRequirement());
    EXPECT_EQ(source.nightly_code_requirement, NightlyCodeRequirement());
    EXPECT_FALSE(source.repo_wait);
    EXPECT_FALSE(source.overridden);
    // Nor on the nightly channel: no way to trust another key.
    const UpdateSource nightly =
        GetUpdateSource(WithSwitches(), UpdateChannel::kNightly);
    EXPECT_EQ(nightly.public_key, BuiltInNightlyPublicKey());
    EXPECT_FALSE(nightly.overridden);
    return;
  }
  EXPECT_EQ(source.manifest_url.spec(),
            "http://127.0.0.1:8000/koan-update.json");
  EXPECT_EQ(source.public_key, ParsePublicKey(kTestPublicKey));
  EXPECT_EQ(source.download_url.spec(),
            "http://127.0.0.1:8000/Koan-99.0.0-arm64.dmg");
  EXPECT_EQ(source.code_requirement, "=certificate leaf = H\"0123\"");
  EXPECT_EQ(source.nightly_code_requirement, "=certificate leaf = H\"0123\"");
  EXPECT_EQ(source.repo_wait, base::Seconds(90));
  EXPECT_TRUE(source.overridden);
  // On the nightly channel too, the switches replace the channel's own.
  const UpdateSource nightly =
      GetUpdateSource(WithSwitches(), UpdateChannel::kNightly);
  EXPECT_EQ(nightly.manifest_url.spec(),
            "http://127.0.0.1:8000/koan-update.json");
  EXPECT_EQ(nightly.public_key, ParsePublicKey(kTestPublicKey));
}

TEST(KoanUpdateSourceTest, BadTestSwitchesKeepTheReleases) {
  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  command_line.AppendSwitchASCII(kManifestUrlSwitch, "file:///tmp/x.json");
  command_line.AppendSwitchASCII(kPublicKeySwitch, "AAAA");
  command_line.AppendSwitchASCII(kDownloadUrlSwitch, "ftp://127.0.0.1/x.dmg");
  command_line.AppendSwitchASCII(kCodeRequirementSwitch, "=anchor apple");
  command_line.AppendSwitchASCII(kRepoWaitSwitch, "0");
  const UpdateSource source = GetUpdateSource(command_line);
  EXPECT_EQ(source.manifest_url, GURL(kManifestUrl));
  EXPECT_EQ(source.public_key, BuiltInPublicKey());
  EXPECT_TRUE(source.download_url.is_empty());
  EXPECT_EQ(source.code_requirement, ReleaseCodeRequirement());
  EXPECT_FALSE(source.repo_wait);
  EXPECT_FALSE(source.overridden);
}

}  // namespace
}  // namespace koan::updates
