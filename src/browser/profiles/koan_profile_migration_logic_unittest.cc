// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/profiles/koan_profile_migration_logic.h"

#include <map>
#include <set>
#include <string>
#include <vector>

#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/strings/strcat.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace koan::real_profiles::migration {
namespace {

using tab_groups::TabGroupColorId;

constexpr char kExtensionA[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
constexpr char kExtensionB[] = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";

// The host's Preferences, as JSON prefs nest koan.containers.user.
std::string HostPreferences(std::string_view containers) {
  return std::string(R"({"koan": {"containers": {"user": )") +
         std::string(containers) + "}}}";
}

base::ListValue ListOf(std::string_view json) {
  return base::JSONReader::Read(json, base::JSON_PARSE_RFC)->GetList().Clone();
}

base::DictValue DictOf(std::string_view json) {
  return *base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
}

Journal TwoEntries() {
  Journal journal;
  Entry work;
  work.container.container = "user:swork";
  work.container.domain = "koanuserswork";
  work.container.name = "Work";
  work.container.color = TabGroupColorId::kGreen;
  work.container.extensions_off = {kExtensionB};
  work.dir = "Profile 1";
  work.extensions = {kExtensionA};
  Entry play;
  play.container.container = "user:splay";
  play.container.domain = "koanusersplay";
  play.container.name = "Play";
  play.dir = "Profile 2";
  play.ublock_on = false;
  journal.entries = {work, play};
  return journal;
}

TEST(KoanProfileMigrationTest, ReadsTheHostsContainersWithTheirProxies) {
  const HostContainers host = ReadHostContainers(
      HostPreferences(base::StrCat({R"([
        {"id": "swork", "name": "Work", "color": 4},
        {"id": "splay", "name": "Play", "extensions_off": [")",
                                    kExtensionB, R"(", "not an id"]},
        {"id": "sproxied", "name": "Tunnel",
         "proxy": {"server": "socks5://127.0.0.1:1080"}},
        {"id": "sbox", "name": "Box", "proxy": {"ssh": "me@box"}},
        {"id": "tthrowaway", "name": "Agent"},
        {"id": "swork", "name": "Again"},
        {"name": "No id"}])"})));
  ASSERT_EQ(4u, host.migrate.size());
  EXPECT_EQ("user:swork", host.migrate[0].container);
  EXPECT_EQ("koanuserswork", host.migrate[0].domain);
  EXPECT_EQ("Work", host.migrate[0].name);
  EXPECT_EQ(TabGroupColorId::kGreen, host.migrate[0].color);
  EXPECT_TRUE(host.migrate[0].extensions_off.empty());
  EXPECT_EQ("user:splay", host.migrate[1].container);
  EXPECT_EQ(std::set<std::string>{kExtensionB}, host.migrate[1].extensions_off);
  EXPECT_FALSE(host.migrate[0].proxy);
  // A proxy of its own goes with it (#795): a fixed server, an SSH host.
  EXPECT_EQ("user:sproxied", host.migrate[2].container);
  EXPECT_EQ(containers::ProxySetting{.server = "socks5://127.0.0.1:1080"},
            host.migrate[2].proxy);
  EXPECT_EQ("user:sbox", host.migrate[3].container);
  EXPECT_EQ(containers::ProxySetting{.ssh = "me@box"}, host.migrate[3].proxy);
}

TEST(KoanProfileMigrationTest, NoContainersInPreferencesThatArentThere) {
  EXPECT_TRUE(ReadHostContainers("").migrate.empty());
  EXPECT_TRUE(ReadHostContainers("not json").migrate.empty());
  EXPECT_TRUE(ReadHostContainers(R"({"koan": {}})").migrate.empty());
  EXPECT_TRUE(ReadHostContainers(R"({"koan": {"containers": {"user": {}}}})")
                  .migrate.empty());
}

TEST(KoanProfileMigrationTest, JournalRoundTrips) {
  Journal journal = TwoEntries();
  journal.stage = Stage::kMoved;
  const std::optional<Journal> read = JournalFromJson(JournalToJson(journal));
  ASSERT_TRUE(read);
  EXPECT_EQ(journal, *read);
  journal.stage = Stage::kMoving;
  EXPECT_EQ(journal, JournalFromJson(JournalToJson(journal)));
}

// A journal with a container's proxy is version 2, so that a build that
// would move the container without it (#757's, which reads only 1) leaves it
// alone; one without is 1, as #757 wrote it, and both are read.
TEST(KoanProfileMigrationTest, JournalKeepsProxiesInItsOwnVersion) {
  const Journal plain = TwoEntries();
  const std::string plain_json = JournalToJson(plain);
  EXPECT_EQ(kJournalVersion, DictOf(plain_json).FindInt("version"));
  EXPECT_EQ(plain, JournalFromJson(plain_json));

  Journal proxied = TwoEntries();
  proxied.entries[0].container.proxy =
      containers::ProxySetting{.server = "socks5://127.0.0.1:1080"};
  proxied.entries[1].container.proxy = containers::ProxySetting{.ssh = "box"};
  const std::string proxied_json = JournalToJson(proxied);
  EXPECT_EQ(kJournalVersionWithProxies,
            DictOf(proxied_json).FindInt("version"));
  EXPECT_EQ(proxied, JournalFromJson(proxied_json));

  // A proxy that can't be read, or in a journal of version 1, is never
  // guessed: the journal isn't acted on.
  base::DictValue bad = DictOf(proxied_json);
  bad.FindList("entries")->front().GetDict().Set(
      "proxy", base::DictValue().Set("server", "socks4://127.0.0.1:1080"));
  EXPECT_FALSE(JournalFromJson(*base::WriteJson(bad)));
  base::DictValue old = DictOf(proxied_json);
  old.Set("version", kJournalVersion);
  EXPECT_FALSE(JournalFromJson(*base::WriteJson(old)));
}

// A journal #757's build left has no "migration": it is version 1's, so
// finishing it marks the migration done at 1 and the next start plans the
// containers with a proxy (#795). A later build's isn't acted on.
TEST(KoanProfileMigrationTest, JournalKnowsTheVersionThatPlannedIt) {
  EXPECT_EQ(kVersion, TwoEntries().migration_version);
  base::DictValue old = DictOf(JournalToJson(TwoEntries()));
  ASSERT_TRUE(old.Remove("migration"));
  const std::optional<Journal> read = JournalFromJson(*base::WriteJson(old));
  ASSERT_TRUE(read);
  EXPECT_EQ(1, read->migration_version);
  EXPECT_EQ(TwoEntries().entries, read->entries);

  base::DictValue later = DictOf(JournalToJson(TwoEntries()));
  later.Set("migration", kVersion + 1);
  EXPECT_FALSE(JournalFromJson(*base::WriteJson(later)));
}

// The journal names the folders a rollback moves and deletes: anything but a
// plain new profile folder and a well-formed container partition is refused.
TEST(KoanProfileMigrationTest, JournalRefusesFoldersItMustNotTouch) {
  for (const char* dir : {"Default", "..", "../x", "Profile 1/Cookies", ""}) {
    Journal journal = TwoEntries();
    journal.entries[0].dir = dir;
    EXPECT_FALSE(JournalFromJson(JournalToJson(journal))) << dir;
  }
  for (const char* domain :
       {"", "koanagentsx", "koanuserS", "def", "koanuser"}) {
    Journal journal = TwoEntries();
    journal.entries[0].container.domain = domain;
    EXPECT_FALSE(JournalFromJson(JournalToJson(journal))) << domain;
  }
  Journal same_dir = TwoEntries();
  same_dir.entries[1].dir = same_dir.entries[0].dir;
  EXPECT_FALSE(JournalFromJson(JournalToJson(same_dir)));
  Journal same_container = TwoEntries();
  same_container.entries[1].container.container =
      same_container.entries[0].container.container;
  EXPECT_FALSE(JournalFromJson(JournalToJson(same_container)));
  Journal agent = TwoEntries();
  agent.entries[0].container.container = "agent:swork";
  EXPECT_FALSE(JournalFromJson(JournalToJson(agent)));
  EXPECT_FALSE(JournalFromJson(""));
  EXPECT_FALSE(JournalFromJson(R"({"version": 3, "stage": "moving",
                                  "entries": []})"));
  EXPECT_FALSE(JournalFromJson(R"({"version": 1, "stage": "done",
                                  "entries": []})"));
}

TEST(KoanProfileMigrationTest, ExtensionsOnInAContainer) {
  Container container;
  container.extensions_off = {kExtensionB};
  EXPECT_EQ(std::vector<std::string>{kExtensionA},
            ExtensionsOnIn(container, {kExtensionA, kExtensionB, kExtensionA}));
  EXPECT_TRUE(ExtensionsOnIn(container, {}).empty());
}

TEST(KoanProfileMigrationTest, MigratedContainersAreKept) {
  base::DictValue migration;
  EXPECT_TRUE(MigratedContainers(migration).empty());
  AddMigratedContainer(migration, "user:swork", "Profile 1");
  AddMigratedContainer(migration, "user:splay", "Profile 2");
  // Never anything that isn't a user container and a profile folder.
  migration.EnsureDict(kContainersKey)->Set("agent:sx", "Profile 3");
  migration.EnsureDict(kContainersKey)->Set("user:sbad", "Default");
  migration.EnsureDict(kContainersKey)->Set("user:snum", 3);
  EXPECT_EQ((ContainerProfiles{{"user:swork", "Profile 1"},
                               {"user:splay", "Profile 2"}}),
            MigratedContainers(migration));
}

TEST(KoanProfileMigrationTest, ARestoredTabIsInItsContainersProfile) {
  const ContainerProfiles migrated = {{"user:swork", "Profile 1"}};
  EXPECT_EQ("Profile 1",
            ProfileOfTabData({{kTabContainerKey, "user:swork"}}, migrated));
  // Its own profile, when it has one, wins.
  EXPECT_EQ("Profile 7", ProfileOfTabData({{kTabContainerKey, "user:swork"},
                                           {kTabProfileKey, "Profile 7"}},
                                          migrated));
  // A container that stayed one, and a tab of the host.
  EXPECT_EQ("", ProfileOfTabData({{kTabContainerKey, "user:skept"}}, migrated));
  EXPECT_EQ("", ProfileOfTabData({{"koan.space", "x"}}, migrated));
}

TEST(KoanProfileMigrationTest, MapsATabsSessionData) {
  const ContainerProfiles migrated = {{"user:swork", "Profile 1"}};
  std::map<std::string, std::string> data = {
      {kTabContainerKey, "user:swork"},
      {kTabSpaceContainerKey, "user:swork"},
      {"koan.space_theme", "{}"}};
  EXPECT_TRUE(MapTabData(data, migrated));
  EXPECT_EQ((std::map<std::string, std::string>{
                {kTabProfileKey, "Profile 1"},
                {kTabSpaceContainerKey, kNoSpaceContainer},
                {kTabSpaceProfileKey, "Profile 1"},
                {"koan.space_theme", "{}"}}),
            data);
  // Again: nothing left to map.
  EXPECT_FALSE(MapTabData(data, migrated));
  // A profile the tab already names wins.
  std::map<std::string, std::string> named = {{kTabContainerKey, "user:swork"},
                                              {kTabProfileKey, "Profile 7"}};
  EXPECT_TRUE(MapTabData(named, migrated));
  EXPECT_EQ((std::map<std::string, std::string>{{kTabProfileKey, "Profile 7"}}),
            named);
  // A tab of a kept container in a migrated container's Space keeps its own.
  std::map<std::string, std::string> kept = {
      {kTabContainerKey, "user:skept"}, {kTabSpaceContainerKey, "user:swork"}};
  EXPECT_TRUE(MapTabData(kept, migrated));
  EXPECT_EQ("user:skept", kept[kTabContainerKey]);
  EXPECT_FALSE(kept.contains(kTabProfileKey));
  EXPECT_EQ("Profile 1", kept[kTabSpaceProfileKey]);
}

TEST(KoanProfileMigrationTest, MigratedContainersLeaveTheHostsList) {
  base::ListValue list = ListOf(R"([{"id": "swork", "name": "Work"},
                                    {"id": "skept", "name": "Kept"}])");
  EXPECT_TRUE(RemoveMigratedContainers(list, {{"user:swork", "Profile 1"}}));
  EXPECT_EQ(ListOf(R"([{"id": "skept", "name": "Kept"}])"), list);
  EXPECT_FALSE(RemoveMigratedContainers(list, {{"user:swork", "Profile 1"}}));
}

TEST(KoanProfileMigrationTest, MapsStoredSpacesAndTheirPinnedTabs) {
  base::ListValue spaces = ListOf(R"([
      {"title": "Work", "container": "user:swork", "pinned": [
        {"url": "https://a.test/", "data": {"koan.container": "user:swork",
                                            "koan.pinned_tab": "x"}}]},
      {"title": "Home", "container": ""},
      {"title": "Kept", "container": "user:skept"}])");
  EXPECT_TRUE(MapStoredSpaces(spaces, {{"user:swork", "Profile 1"}}));
  EXPECT_EQ(ListOf(R"([
      {"title": "Work", "container": "", "profile": "Profile 1", "pinned": [
        {"url": "https://a.test/", "data": {"koan.tab_profile": "Profile 1",
                                            "koan.pinned_tab": "x"}}]},
      {"title": "Home", "container": ""},
      {"title": "Kept", "container": "user:skept"}])"),
            spaces);
  EXPECT_FALSE(MapStoredSpaces(spaces, {{"user:swork", "Profile 1"}}));
}

TEST(KoanProfileMigrationTest, MapsWindowSyncsSpacesAndTabs) {
  base::DictValue state = DictOf(R"({
      "spaces": [{"id": "1", "container": "user:swork"},
                 {"id": "2", "container": ""}],
      "items": [{"id": "e", "kind": "essential", "container": "user:swork"},
                {"id": "p", "kind": "pinned", "container": "user:skept"}]})");
  EXPECT_TRUE(MapWindowSyncState(state, {{"user:swork", "Profile 1"}}));
  EXPECT_EQ(DictOf(R"({
      "spaces": [{"id": "1", "container": "", "profile": "Profile 1"},
                 {"id": "2", "container": ""}],
      "items": [{"id": "e", "kind": "essential", "container": "",
                 "profile": "Profile 1"},
                {"id": "p", "kind": "pinned", "container": "user:skept"}]})"),
            state);
  EXPECT_FALSE(MapWindowSyncState(state, {{"user:swork", "Profile 1"}}));
}

TEST(KoanProfileMigrationTest, MapsClosedTabs) {
  base::ListValue closed = ListOf(R"([
      {"id": "1", "data": {"koan.container": "user:swork"}},
      {"id": "2", "data": {"koan.space_theme": "{}"}}])");
  EXPECT_TRUE(MapClosedTabs(closed, {{"user:swork", "Profile 1"}}));
  EXPECT_EQ(ListOf(R"([
      {"id": "1", "data": {"koan.tab_profile": "Profile 1"}},
      {"id": "2", "data": {"koan.space_theme": "{}"}}])"),
            closed);
}

}  // namespace
}  // namespace koan::real_profiles::migration
