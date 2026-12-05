// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/profiles/koan_profile_list.h"

#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/scoped_feature_list.h"
#include "base/values.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::real_profiles {
namespace {

using tab_groups::TabGroupColorId;

// The containers' palette (containers::UserContainerColors()), which the
// browser side passes.
constexpr TabGroupColorId kPalette[] = {
    TabGroupColorId::kBlue,   TabGroupColorId::kCyan,   TabGroupColorId::kGreen,
    TabGroupColorId::kYellow, TabGroupColorId::kOrange, TabGroupColorId::kRed,
    TabGroupColorId::kPink,   TabGroupColorId::kPurple,
};

TEST(KoanProfileListTest, AProfileDirIsAPlainFolderOtherThanChromiumsOwn) {
  EXPECT_TRUE(IsProfileDir("Profile 1"));
  EXPECT_TRUE(IsProfileDir("Profile 12"));
  // The host, Chromium's system and guest profiles: never Koan profiles.
  EXPECT_FALSE(IsProfileDir("Default"));
  EXPECT_FALSE(IsProfileDir("System Profile"));
  EXPECT_FALSE(IsProfileDir("Guest Profile"));
  // Anything that would leave "User Data", or isn't one name.
  EXPECT_FALSE(IsProfileDir(""));
  EXPECT_FALSE(IsProfileDir("."));
  EXPECT_FALSE(IsProfileDir(".."));
  EXPECT_FALSE(IsProfileDir("../Profile 1"));
  EXPECT_FALSE(IsProfileDir("Profile 1/Cookies"));
  EXPECT_FALSE(IsProfileDir("Profile\\1"));
  EXPECT_FALSE(IsProfileDir("Profile\n1"));
}

TEST(KoanProfileListTest, NamesFollowTheContainersRules) {
  EXPECT_TRUE(IsValidProfileName(u"Work"));
  EXPECT_TRUE(IsValidProfileName(u"  Work  "));
  EXPECT_FALSE(IsValidProfileName(u""));
  EXPECT_FALSE(IsValidProfileName(u"   "));
  EXPECT_FALSE(IsValidProfileName(u"Wo\trk"));
  EXPECT_TRUE(IsValidProfileName(std::u16string(kMaxProfileNameLength, u'a')));
  EXPECT_FALSE(
      IsValidProfileName(std::u16string(kMaxProfileNameLength + 1, u'a')));
}

TEST(KoanProfileListTest, ParseDropsWhatIsNotAProfile) {
  base::ListValue list;
  list.Append(base::DictValue()
                  .Set("dir", "Profile 1")
                  .Set("name", "Work")
                  .Set("color", static_cast<int>(TabGroupColorId::kRed)));
  // No name, the host's folder, a path, not a dict, a repeated folder.
  list.Append(base::DictValue().Set("dir", "Profile 2"));
  list.Append(base::DictValue().Set("dir", "Default").Set("name", "Host"));
  list.Append(base::DictValue().Set("dir", "../x").Set("name", "Out"));
  list.Append("Profile 3");
  list.Append(base::DictValue().Set("dir", "Profile 1").Set("name", "Again"));
  // An unknown colour is blue.
  list.Append(base::DictValue()
                  .Set("dir", "Profile 4")
                  .Set("name", "Home")
                  .Set("color", 999));
  const std::vector<KoanProfile> parsed = ParseProfiles(list);
  ASSERT_EQ(2u, parsed.size());
  EXPECT_EQ(
      (KoanProfile{
          .dir = "Profile 1", .name = "Work", .color = TabGroupColorId::kRed}),
      parsed[0]);
  EXPECT_EQ(
      (KoanProfile{
          .dir = "Profile 4", .name = "Home", .color = TabGroupColorId::kBlue}),
      parsed[1]);
  EXPECT_EQ(parsed[1], FindProfile(list, "Profile 4"));
  EXPECT_FALSE(FindProfile(list, "Profile 2"));
  EXPECT_FALSE(FindProfile(list, "Default"));
}

TEST(KoanProfileListTest, AddTakesTheFirstFreeColourAndATrimmedName) {
  base::ListValue list;
  const std::optional<KoanProfile> work =
      AddProfile(list, "Profile 1", u"  Work  ", kPalette);
  ASSERT_TRUE(work);
  EXPECT_EQ(
      (KoanProfile{
          .dir = "Profile 1", .name = "Work", .color = TabGroupColorId::kBlue}),
      *work);
  ASSERT_TRUE(SetProfileColor(list, "Profile 1", TabGroupColorId::kCyan));
  // Blue is free again; turquoise isn't.
  const std::optional<KoanProfile> home =
      AddProfile(list, "Profile 2", u"Home", kPalette);
  ASSERT_TRUE(home);
  EXPECT_EQ(TabGroupColorId::kBlue, home->color);
  // Once every colour is taken, round again.
  for (int i = 3; i <= 8; ++i) {
    ASSERT_TRUE(
        AddProfile(list, "Profile " + base::NumberToString(i), u"P", kPalette));
  }
  EXPECT_EQ(TabGroupColorId::kBlue,
            AddProfile(list, "Profile 9", u"Ninth", kPalette)->color);
  EXPECT_EQ(9u, ParseProfiles(list).size());
}

TEST(KoanProfileListTest, AddRefusesAndLeavesTheListAsItWas) {
  base::ListValue list;
  ASSERT_TRUE(AddProfile(list, "Profile 1", u"Work", kPalette));
  const base::ListValue before = list.Clone();
  // A listed folder, the host's, a name the rules refuse, no palette.
  EXPECT_FALSE(AddProfile(list, "Profile 1", u"Again", kPalette));
  EXPECT_FALSE(AddProfile(list, "Default", u"Host", kPalette));
  EXPECT_FALSE(AddProfile(list, "Profile 2", u"  ", kPalette));
  EXPECT_FALSE(AddProfile(list, "Profile 2", u"Work", {}));
  EXPECT_EQ(before, list);
}

TEST(KoanProfileListTest, RenameRecolourRemove) {
  base::ListValue list;
  ASSERT_TRUE(AddProfile(list, "Profile 1", u"Work", kPalette));
  ASSERT_TRUE(AddProfile(list, "Profile 2", u"Home", kPalette));

  EXPECT_TRUE(RenameProfile(list, "Profile 1", u" Day job "));
  EXPECT_EQ("Day job", FindProfile(list, "Profile 1")->name);
  EXPECT_FALSE(RenameProfile(list, "Profile 1", u""));
  EXPECT_FALSE(RenameProfile(list, "Profile 9", u"Nobody"));
  EXPECT_EQ("Day job", FindProfile(list, "Profile 1")->name);

  EXPECT_TRUE(SetProfileColor(list, "Profile 2", TabGroupColorId::kPurple));
  EXPECT_EQ(TabGroupColorId::kPurple, FindProfile(list, "Profile 2")->color);
  EXPECT_FALSE(
      SetProfileColor(list, "Profile 2", TabGroupColorId::kNumEntries));
  EXPECT_FALSE(SetProfileColor(list, "Profile 9", TabGroupColorId::kRed));

  EXPECT_TRUE(RemoveProfile(list, "Profile 1"));
  EXPECT_FALSE(RemoveProfile(list, "Profile 1"));
  ASSERT_EQ(1u, ParseProfiles(list).size());
  EXPECT_EQ("Profile 2", ParseProfiles(list)[0].dir);
}

TEST(KoanProfileListTest, ListedProfilePathIsByFolderName) {
  TestingPrefServiceSimple local_state;
  local_state.registry()->RegisterListPref(prefs::kRealProfiles);
  base::ListValue list;
  ASSERT_TRUE(AddProfile(list, "Profile 1", u"Work", kPalette));
  local_state.SetList(prefs::kRealProfiles, std::move(list));
  const base::FilePath user_data(FILE_PATH_LITERAL("/home/u/User Data"));
  EXPECT_TRUE(IsListedProfilePath(
      local_state, user_data.Append(FILE_PATH_LITERAL("Profile 1"))));
  EXPECT_FALSE(IsListedProfilePath(
      local_state, user_data.Append(FILE_PATH_LITERAL("Profile 2"))));
  EXPECT_FALSE(IsListedProfilePath(
      local_state, user_data.Append(FILE_PATH_LITERAL("Default"))));
}

// #751: a listed profile has no windows of its own only with the flag on, by
// full path or folder name (the last used profile is stored as a name).
TEST(KoanProfileListTest, HostedOnlyWithTheFlag) {
  TestingPrefServiceSimple local_state;
  local_state.registry()->RegisterListPref(prefs::kRealProfiles);
  base::ListValue list;
  ASSERT_TRUE(AddProfile(list, "Profile 1", u"Work", kPalette));
  local_state.SetList(prefs::kRealProfiles, std::move(list));
  const base::FilePath user_data(FILE_PATH_LITERAL("/home/u/User Data"));
  const base::FilePath listed =
      user_data.Append(FILE_PATH_LITERAL("Profile 1"));
  {
    base::test::ScopedFeatureList off;
    off.InitAndDisableFeature(features::kKoanRealProfiles);
    EXPECT_FALSE(IsHostedProfilePath(local_state, listed));
  }
  base::test::ScopedFeatureList on(features::kKoanRealProfiles);
  EXPECT_TRUE(IsHostedProfilePath(local_state, listed));
  EXPECT_TRUE(IsHostedProfilePath(
      local_state, base::FilePath(FILE_PATH_LITERAL("Profile 1"))));
  EXPECT_FALSE(IsHostedProfilePath(
      local_state, user_data.Append(FILE_PATH_LITERAL("Default"))));
  EXPECT_FALSE(IsHostedProfilePath(
      local_state, user_data.Append(FILE_PATH_LITERAL("Profile 2"))));
}

// The Space <-> profile mapping.

TEST(KoanProfileListTest, ASpaceUsesAListedProfileElseDefault) {
  base::ListValue list;
  ASSERT_TRUE(AddProfile(list, "Profile 1", u"Work", kPalette));
  EXPECT_EQ("Profile 1", ListedSpaceProfile(list, "Profile 1"));
  // Default, a deleted profile, a container id, garbage: Default.
  EXPECT_EQ("", ListedSpaceProfile(list, ""));
  EXPECT_EQ("", ListedSpaceProfile(list, "Profile 2"));
  EXPECT_EQ("", ListedSpaceProfile(list, "user:swork"));
  EXPECT_EQ("", ListedSpaceProfile(list, "none"));
  ASSERT_TRUE(RemoveProfile(list, "Profile 1"));
  EXPECT_EQ("", ListedSpaceProfile(list, "Profile 1"));
}

TEST(KoanProfileListTest, AStoredSpaceKeepsItsOldContainerForTheMigration) {
  // A Space stored before #749: a container, no profile.
  base::DictValue old_space =
      base::DictValue().Set("title", "Work").Set("container", "user:swork");
  EXPECT_EQ((StoredSpaceProfile{.profile = "", .container = "user:swork"}),
            ReadSpaceProfile(old_space));

  // Given a profile, it still names its container (read by #757).
  WriteSpaceProfile(old_space, "Profile 1");
  EXPECT_EQ(
      (StoredSpaceProfile{.profile = "Profile 1", .container = "user:swork"}),
      ReadSpaceProfile(old_space));

  // Back to Default: no key, as a Space stored with the flag off.
  WriteSpaceProfile(old_space, "");
  EXPECT_EQ(
      base::DictValue().Set("title", "Work").Set("container", "user:swork"),
      old_space);
  EXPECT_EQ(StoredSpaceProfile(), ReadSpaceProfile(base::DictValue()));
}

}  // namespace
}  // namespace koan::real_profiles
