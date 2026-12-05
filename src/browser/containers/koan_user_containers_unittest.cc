// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/containers/koan_user_containers.h"

#include <string>

#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::containers {
namespace {

using tab_groups::TabGroupColorId;

const ContainerId kWork{.kind = ContainerKind::kUser, .id = "swork"};
const ContainerId kHome{.kind = ContainerKind::kUser, .id = "shome"};

TEST(UserContainersTest, SpaceContainerIsASavedUserContainer) {
  EXPECT_EQ(kWork, SpaceContainerFromString("user:swork"));
  // None, an agent's, a throwaway one, garbage: no container.
  EXPECT_FALSE(SpaceContainerFromString(""));
  EXPECT_FALSE(SpaceContainerFromString("none"));
  EXPECT_FALSE(SpaceContainerFromString("agent:swork"));
  EXPECT_FALSE(SpaceContainerFromString("user:twork"));
  EXPECT_FALSE(SpaceContainerFromString("user:sWork"));
}

TEST(UserContainersTest, ParseDropsWhatIsNotAContainer) {
  base::ListValue list;
  list.Append(base::DictValue()
                  .Set("id", "swork")
                  .Set("name", "Work")
                  .Set("color", static_cast<int>(TabGroupColorId::kRed)));
  // Not a saved id, no name, not a dict, a repeated id.
  list.Append(base::DictValue().Set("id", "tthrow").Set("name", "Throwaway"));
  list.Append(base::DictValue().Set("id", "snoname"));
  list.Append("swork");
  list.Append(base::DictValue().Set("id", "swork").Set("name", "Again"));
  // An unknown colour is blue (grey is no container colour).
  list.Append(base::DictValue()
                  .Set("id", "shome")
                  .Set("name", "Home")
                  .Set("color", static_cast<int>(TabGroupColorId::kGrey)));
  const std::vector<UserContainer> parsed = ParseUserContainers(list);
  ASSERT_EQ(2u, parsed.size());
  EXPECT_EQ((UserContainer{
                .id = kWork, .name = "Work", .color = TabGroupColorId::kRed}),
            parsed[0]);
  EXPECT_EQ((UserContainer{
                .id = kHome, .name = "Home", .color = TabGroupColorId::kBlue}),
            parsed[1]);
}

TEST(UserContainersTest, AddTakesTheFirstFreeColourInFirefoxsOrder) {
  base::ListValue list;
  const std::optional<UserContainer> first =
      AddUserContainer(list, u"  Work  ");
  ASSERT_TRUE(first);
  EXPECT_EQ("Work", first->name);
  EXPECT_EQ(ContainerKind::kUser, first->id.kind);
  EXPECT_TRUE(first->id.persistent());
  EXPECT_EQ(TabGroupColorId::kBlue, first->color);
  const std::optional<UserContainer> second = AddUserContainer(list, u"Home");
  ASSERT_TRUE(second);
  EXPECT_EQ(TabGroupColorId::kCyan, second->color);
  EXPECT_NE(first->id, second->id);
  EXPECT_EQ((std::vector<UserContainer>{*first, *second}),
            ParseUserContainers(list));

  // Eight colours, then round again.
  for (int i = 0; i < 6; ++i) {
    ASSERT_TRUE(AddUserContainer(list, u"More"));
  }
  EXPECT_EQ(TabGroupColorId::kPurple, ParseUserContainers(list)[7].color);
  EXPECT_EQ(TabGroupColorId::kBlue, AddUserContainer(list, u"Ninth")->color);
}

TEST(UserContainersTest, AddRefusesBadNames) {
  base::ListValue list;
  EXPECT_FALSE(AddUserContainer(list, u""));
  EXPECT_FALSE(AddUserContainer(list, u"   "));
  EXPECT_FALSE(AddUserContainer(list, u"a\nb"));
  EXPECT_FALSE(AddUserContainer(list, std::u16string(65, u'x')));
  EXPECT_TRUE(list.empty());
  EXPECT_TRUE(AddUserContainer(list, std::u16string(64, u'x')));
}

// An import's lookup (#656): by the exact name, the first one listed.
TEST(UserContainersTest, FindByName) {
  base::ListValue list;
  const std::optional<UserContainer> work = AddUserContainer(list, u"Work");
  ASSERT_TRUE(work);
  ASSERT_TRUE(AddUserContainer(list, u"Work"));
  EXPECT_EQ(work->id, FindUserContainer(list, u"Work"));
  EXPECT_FALSE(FindUserContainer(list, u"work"));
  EXPECT_FALSE(FindUserContainer(list, u"Home"));
  EXPECT_FALSE(FindUserContainer(base::ListValue(), u"Work"));
}

TEST(UserContainersTest, ProxyIsReadValidated) {
  base::ListValue list;
  list.Append(base::DictValue()
                  .Set("id", "swork")
                  .Set("name", "Work")
                  .Set("proxy", base::DictValue().Set(
                                    "server", "socks5://127.0.0.1:1080")));
  // An invalid proxy reads as none; the container stays.
  list.Append(
      base::DictValue()
          .Set("id", "shome")
          .Set("name", "Home")
          .Set("proxy", base::DictValue().Set("server", "socks4://h:1")));
  const std::vector<UserContainer> parsed = ParseUserContainers(list);
  ASSERT_EQ(2u, parsed.size());
  EXPECT_EQ((ProxySetting{.server = "socks5://127.0.0.1:1080"}),
            parsed[0].proxy);
  EXPECT_FALSE(parsed[1].proxy);
}

TEST(UserContainersTest, SetProxySavesAndRemoves) {
  base::ListValue list;
  const std::optional<UserContainer> work = AddUserContainer(list, u"Work");
  const std::optional<UserContainer> home = AddUserContainer(list, u"Home");
  ASSERT_TRUE(work && home);
  const ProxySetting setting{.server = "socks5://127.0.0.1:1080"};

  EXPECT_TRUE(SetUserContainerProxy(list, work->id, setting));
  std::vector<UserContainer> parsed = ParseUserContainers(list);
  EXPECT_EQ(setting, parsed[0].proxy);
  EXPECT_FALSE(parsed[1].proxy);
  // The rest of the entry is kept.
  EXPECT_EQ("Work", parsed[0].name);
  EXPECT_EQ(work->color, parsed[0].color);

  EXPECT_TRUE(SetUserContainerProxy(list, work->id, std::nullopt));
  EXPECT_FALSE(ParseUserContainers(list)[0].proxy);
  EXPECT_FALSE(list[0].GetDict().contains("proxy"));

  // Not one of the user's containers.
  EXPECT_FALSE(SetUserContainerProxy(list, kHome, setting));
  EXPECT_FALSE(SetUserContainerProxy(
      list, {.kind = ContainerKind::kAgent, .id = work->id.id}, setting));
  EXPECT_FALSE(SetUserContainerProxy(
      list, {.kind = ContainerKind::kUser, .id = "twork"}, setting));
}

// What the New Profile dialog (koan_space_profile_menu.cc) refuses, and why:
// its Create is off while the name is empty, and the others get a message.
TEST(UserContainersTest, CheckNameSaysWhy) {
  using enum UserContainerNameError;
  EXPECT_EQ(kEmpty, CheckUserContainerName(u""));
  EXPECT_EQ(kEmpty, CheckUserContainerName(u"   "));
  EXPECT_EQ(kEmpty, CheckUserContainerName(u" \t\n "));
  EXPECT_EQ(kNone, CheckUserContainerName(u"Work"));
  EXPECT_EQ(kNone, CheckUserContainerName(u"  Work  "));
  // 64 characters is the most, white space at the ends not counted.
  EXPECT_EQ(kNone, CheckUserContainerName(std::u16string(64, u'x')));
  EXPECT_EQ(kNone,
            CheckUserContainerName(u"  " + std::u16string(64, u'x') + u"  "));
  EXPECT_EQ(kTooLong, CheckUserContainerName(std::u16string(65, u'x')));
  EXPECT_EQ(kControlCharacter, CheckUserContainerName(u"a\nb"));
  EXPECT_EQ(kControlCharacter, CheckUserContainerName(u"a\u0007b"));
}

// Settings > Profiles (#477): rename and recolour change only the named
// profile, and refuse what Add refuses.
TEST(UserContainersTest, RenameAndRecolour) {
  base::ListValue list;
  const UserContainer work = *AddUserContainer(list, u"Work");
  const UserContainer home = *AddUserContainer(list, u"Home");

  EXPECT_TRUE(RenameUserContainer(list, work.id, u"  Day job "));
  EXPECT_TRUE(SetUserContainerColor(list, work.id, TabGroupColorId::kRed));
  std::vector<UserContainer> parsed = ParseUserContainers(list);
  ASSERT_EQ(2u, parsed.size());
  EXPECT_EQ(
      (UserContainer{
          .id = work.id, .name = "Day job", .color = TabGroupColorId::kRed}),
      parsed[0]);
  EXPECT_EQ(home, parsed[1]);

  // Refused: a bad name, a colour profiles don't have, a profile the list
  // doesn't have (also an agent's or a throwaway one with the same id).
  const base::ListValue before = list.Clone();
  EXPECT_FALSE(RenameUserContainer(list, work.id, u" "));
  EXPECT_FALSE(RenameUserContainer(list, work.id, u"a\tb"));
  EXPECT_FALSE(RenameUserContainer(list, work.id, std::u16string(65, u'x')));
  EXPECT_FALSE(SetUserContainerColor(list, work.id, TabGroupColorId::kGrey));
  EXPECT_FALSE(RenameUserContainer(list, kWork, u"Other"));
  EXPECT_FALSE(RenameUserContainer(
      list, {.kind = ContainerKind::kAgent, .id = work.id.id}, u"Other"));
  EXPECT_FALSE(SetUserContainerColor(list, kHome, TabGroupColorId::kRed));
  EXPECT_EQ(before, list);

  EXPECT_EQ(8u, UserContainerColors().size());
  for (TabGroupColorId color : UserContainerColors()) {
    EXPECT_TRUE(SetUserContainerColor(list, home.id, color));
    EXPECT_EQ(color, ParseUserContainers(list)[1].color);
  }
}

// Deleting takes out only that profile, and its Spaces read as Default.
TEST(UserContainersTest, RemoveAndListedSpaceContainer) {
  base::ListValue list;
  const UserContainer work = *AddUserContainer(list, u"Work");
  const UserContainer home = *AddUserContainer(list, u"Home");
  const std::string work_text = Serialize(work.id);
  EXPECT_EQ(work.id, ListedSpaceContainer(list, work_text));
  EXPECT_EQ(home.id, ListedSpaceContainer(list, Serialize(home.id)));
  // Not one of the user's saved containers, or not listed: Default.
  EXPECT_FALSE(ListedSpaceContainer(list, ""));
  EXPECT_FALSE(ListedSpaceContainer(list, "none"));
  EXPECT_FALSE(ListedSpaceContainer(list, Serialize(kWork)));
  EXPECT_FALSE(ListedSpaceContainer(
      list, Serialize({.kind = ContainerKind::kAgent, .id = work.id.id})));

  EXPECT_FALSE(RemoveUserContainer(list, kWork));
  EXPECT_EQ(2u, list.size());
  EXPECT_TRUE(RemoveUserContainer(list, work.id));
  EXPECT_EQ(std::vector<UserContainer>{home}, ParseUserContainers(list));
  EXPECT_FALSE(ListedSpaceContainer(list, work_text));
  EXPECT_EQ(home.id, ListedSpaceContainer(list, Serialize(home.id)));
  EXPECT_FALSE(RemoveUserContainer(list, work.id));
}

// The rules of .agent/notes/upstream/space-containers.md, by number.
TEST(NewTabContainerTest, Rules) {
  const std::string work = "user:swork";
  const std::string home = "user:shome";

  // 5: a tab no page opened takes its Space's container, or the default.
  EXPECT_EQ(work, NewTabContainer({.space_container = work}));
  EXPECT_EQ("", NewTabContainer({}));

  // 1, 2: an opener, or a page no container holds: upstream.
  EXPECT_EQ(std::nullopt,
            NewTabContainer({.has_opener = true, .space_container = work}));
  EXPECT_EQ(std::nullopt,
            NewTabContainer({.container_url = false, .space_container = work}));
  EXPECT_EQ(std::nullopt, NewTabContainer({.has_opener = true,
                                           .route_container = home,
                                           .space_container = work}));

  // 5: a page's tab takes its Space's container too (#744), whatever the
  // page's partition: a page of another profile can't open one into a Space.
  EXPECT_EQ(work,
            NewTabContainer({.from_page = true, .space_container = work}));
  EXPECT_EQ("", NewTabContainer({.from_page = true}));

  // 3: an agent's page's tab stays in the agent's partition.
  EXPECT_EQ(std::nullopt, NewTabContainer({.from_page = true,
                                           .from_agent = true,
                                           .space_container = work}));
  EXPECT_EQ(std::nullopt, NewTabContainer({.from_page = true,
                                           .from_agent = true,
                                           .route_container = home}));

  // 4: a routed tab, a page's or not, takes the routed Space's container.
  EXPECT_EQ(home, NewTabContainer(
                      {.route_container = home, .space_container = work}));
  EXPECT_EQ(home, NewTabContainer({.from_page = true,
                                   .route_container = home,
                                   .space_container = work}));
  EXPECT_EQ("", NewTabContainer({.from_page = true,
                                 .route_container = "",
                                 .space_container = work}));
}

// #744: a tab in a Space is in the Space's profile; what keeps one where it
// is.
TEST(SpaceTabProfileTest, OnlyAUserTabInAnotherPartitionReopens) {
  const std::string work = "user:swork";
  const std::string home = "user:shome";

  EXPECT_FALSE(MustReopenInSpaceProfile({}));
  EXPECT_FALSE(MustReopenInSpaceProfile(
      {.tab_container = work, .space_container = work}));
  // Another profile, or the default, in either direction.
  EXPECT_TRUE(MustReopenInSpaceProfile(
      {.tab_container = home, .space_container = work}));
  EXPECT_TRUE(MustReopenInSpaceProfile({.space_container = work}));
  EXPECT_TRUE(MustReopenInSpaceProfile({.tab_container = work}));

  // An agent's tab, or one an agent holds.
  EXPECT_FALSE(MustReopenInSpaceProfile(
      {.agent = true, .tab_container = "agent:tsomething"}));
  EXPECT_FALSE(MustReopenInSpaceProfile(
      {.agent = true, .tab_container = home, .space_container = work}));
  // chrome://settings and the like stay where upstream put them.
  EXPECT_FALSE(MustReopenInSpaceProfile(
      {.container_url = false, .space_container = work}));
  // window.open()'s tab, until it asks for its first page.
  EXPECT_FALSE(MustReopenInSpaceProfile({.opener_waiting = true,
                                         .tab_container = home,
                                         .space_container = work}));
  // A deleted profile's tab is closing.
  EXPECT_FALSE(MustReopenInSpaceProfile(
      {.deleted_profile = true, .tab_container = home}));

  // #756, real profiles: a tab of another profile reopens even in the same
  // (default) partition of it, unless something above keeps it.
  EXPECT_TRUE(MustReopenInSpaceProfile({.other_profile = true}));
  EXPECT_FALSE(
      MustReopenInSpaceProfile({.agent = true, .other_profile = true}));
  EXPECT_FALSE(MustReopenInSpaceProfile(
      {.container_url = false, .other_profile = true}));
  EXPECT_FALSE(MustReopenInSpaceProfile(
      {.opener_waiting = true, .other_profile = true}));
  EXPECT_FALSE(MustReopenInSpaceProfile(
      {.deleted_profile = true, .other_profile = true}));
}

TEST(ContainerLineTest, OnlyAnotherUserContainerShows) {
  const ContainerId agent{.kind = ContainerKind::kAgent, .id = "tagent"};
  EXPECT_FALSE(ShowsContainerLine(std::nullopt, std::nullopt));
  EXPECT_FALSE(ShowsContainerLine(std::nullopt, kWork));
  EXPECT_FALSE(ShowsContainerLine(kWork, kWork));
  EXPECT_TRUE(ShowsContainerLine(kWork, std::nullopt));
  EXPECT_TRUE(ShowsContainerLine(kWork, kHome));
  EXPECT_FALSE(ShowsContainerLine(agent, std::nullopt));
}

TEST(EssentialsProfilesTest, OffShowsEveryEssentialInOneGrid) {
  EssentialsProfiles profiles;
  profiles.shown = "work";
  profiles.spaces = {"work", "home"};
  EXPECT_EQ("", profiles.GridOf("home"));
  EXPECT_TRUE(profiles.Shows("home"));
  EXPECT_TRUE(profiles.Shows(""));
}

TEST(EssentialsProfilesTest, OnlyTheActiveSpacesProfileShows) {
  EssentialsProfiles profiles;
  profiles.separate = true;
  profiles.spaces = {"work", "home"};
  // A Space with a profile shows its profile's Essentials only.
  profiles.shown = "work";
  EXPECT_TRUE(profiles.Shows("work"));
  EXPECT_FALSE(profiles.Shows("home"));
  EXPECT_FALSE(profiles.Shows(""));
  // A Space without one shows the Essentials without one.
  profiles.shown = "";
  EXPECT_TRUE(profiles.Shows(""));
  EXPECT_FALSE(profiles.Shows("work"));
}

TEST(EssentialsProfilesTest, AProfileNoSpaceHasIsInTheDefaultGrid) {
  EssentialsProfiles profiles;
  profiles.separate = true;
  profiles.spaces = {"work"};
  EXPECT_EQ("work", profiles.GridOf("work"));
  EXPECT_EQ("", profiles.GridOf("old"));
  EXPECT_EQ("", profiles.GridOf(""));
  EXPECT_TRUE(profiles.Shows("old"));
  EXPECT_FALSE(profiles.Shows("work"));
}

TEST(EssentialsProfilesTest, OnlyAUserContainerHasAKey) {
  const ContainerId agent{.kind = ContainerKind::kAgent, .id = "tagent"};
  EXPECT_EQ(Serialize(kWork), EssentialsKeyOf(kWork));
  EXPECT_NE(EssentialsKeyOf(kWork), EssentialsKeyOf(kHome));
  EXPECT_EQ("", EssentialsKeyOf(agent));
  EXPECT_EQ("", EssentialsKeyOf(std::nullopt));
}

}  // namespace
}  // namespace koan::containers
