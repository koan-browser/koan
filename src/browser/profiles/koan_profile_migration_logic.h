// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_PROFILES_KOAN_PROFILE_MIGRATION_LOGIC_H_
#define KOAN_BROWSER_PROFILES_KOAN_PROFILE_MIGRATION_LOGIC_H_

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/values.h"
#include "components/tab_groups/tab_group_color.h"
#include "koan/browser/containers/koan_container_proxy.h"

// The migration of the user's containers to real profiles (#757, tracker
// #742, .agent/notes/upstream/real-profiles.md "Migration"): with
// features::kKoanRealProfiles on, each saved user container (#318) becomes a
// Koan profile ("User Data/Profile N") once, with its data. This is the pure
// part: what the host profile's Preferences say, the journal the migration
// keeps on disk, and the rewrites of the host's state from containers to
// profiles. Unit-tested in //koan/test:koan_unittests; the file moves are
// koan_profile_migration_files.h, the browser side
// koan_profile_migration.h.
namespace koan::real_profiles::migration {

// The migration's version, in prefs::kProfileMigration once it is done.
// 1 (#757) left the containers with a proxy of their own; 2 (#795) moves
// them too, each with its proxy, now that a real profile has one: a start
// whose migration was done at 1 migrates them then (the host's list has
// only them left).
inline constexpr int kVersion = 2;

// The journal's own versions: 1 as #757 wrote it, and 2 once it has a
// container with a proxy, so that a build before #795 (which reads only 1
// and would move it without its proxy) leaves such a journal alone. A
// journal without a proxy is still 1, as before.
inline constexpr int kJournalVersion = 1;
inline constexpr int kJournalVersionWithProxies = 2;

// A start whose file phase failed rolls it back; after this many the
// containers are left as they are.
inline constexpr int kMaxFailedAttempts = 3;

// prefs::kProfileMigration's keys.
inline constexpr char kVersionKey[] = "version";
inline constexpr char kContainersKey[] = "containers";
inline constexpr char kFailedAttemptsKey[] = "failed_attempts";
// The containers whose history a run copied into their profile (Serialize()d):
// the next start queues the host's deletion of it.
inline constexpr char kHistoryCopiedKey[] = "history_copied";

// The keys of a tab's Koan session data (koan_session_data.h) this rewrites:
// the tab's container (containers::kContainerSessionKey) and real profile
// (kTabProfileSessionKey), and its Space's (koan_workspaces.cc).
inline constexpr char kTabContainerKey[] = "koan.container";
inline constexpr char kTabProfileKey[] = "koan.tab_profile";
inline constexpr char kTabSpaceContainerKey[] = "koan.space_container";
inline constexpr char kTabSpaceProfileKey[] = "koan.space_profile";
// A Space's "no container" in its tabs' data.
inline constexpr char kNoSpaceContainer[] = "none";

// A saved user container that becomes a profile.
struct Container {
  Container();
  Container(const Container&);
  Container& operator=(const Container&);
  Container(Container&&);
  Container& operator=(Container&&);
  ~Container();

  // containers::Serialize()d ("user:s…"): what Spaces, tabs and history
  // name it by.
  std::string container;
  // Its storage partition's domain: its folder is
  // "<host>/Storage/ext/<domain>/def".
  std::string domain;
  std::string name;
  tab_groups::TabGroupColorId color = tab_groups::TabGroupColorId::kBlue;
  // The extensions that are off in it (#473).
  std::set<std::string> extensions_off;
  // Its proxy (#445, #470), which its profile gets (#795).
  std::optional<containers::ProxySetting> proxy;

  friend bool operator==(const Container&, const Container&) = default;
};

// The host profile's saved user containers, from its Preferences file (read
// before the profile loads).
struct HostContainers {
  HostContainers();
  HostContainers(HostContainers&&);
  HostContainers& operator=(HostContainers&&);
  ~HostContainers();

  // Those that become profiles, in the list's order: all of them, those
  // with a proxy of their own too (#795).
  std::vector<Container> migrate;
};
HostContainers ReadHostContainers(std::string_view preferences_json);

// One container's move, as the journal keeps it.
struct Entry {
  Entry();
  Entry(const Entry&);
  Entry& operator=(const Entry&);
  Entry(Entry&&);
  Entry& operator=(Entry&&);
  ~Entry();

  Container container;
  // The new profile's folder in "User Data" ("Profile 3").
  std::string dir;
  // The extensions on in the container (on in the host and not off in it),
  // from the Chrome Web Store: their storage is copied, then they are
  // installed in the profile.
  std::vector<std::string> extensions;
  // Whether Koan's built-in uBlock Origin is on in it.
  bool ublock_on = true;

  friend bool operator==(const Entry&, const Entry&) = default;
};

// Where the migration is, as its journal says. A start that finds the
// journal goes on from there.
enum class Stage {
  // The profile folders are planned and the containers' folders may be
  // moving; nothing is registered yet.
  kMoving,
  // Every container's data is in its profile folder: the profiles are
  // registered and the rest (host state, history, extensions) is done at
  // the profiles' load, again at each start until the migration is done.
  kMoved,
};

struct Journal {
  Journal();
  Journal(const Journal&);
  Journal& operator=(const Journal&);
  Journal(Journal&&);
  Journal& operator=(Journal&&);
  ~Journal();

  Stage stage = Stage::kMoving;
  std::vector<Entry> entries;
  // The migration version that planned it (kVersion). A journal #757's
  // build left (version 1, without the key) is finished as it is, and the
  // migration is then marked done at 1 only: the next start plans version
  // 2's moves (the containers with a proxy).
  int migration_version = kVersion;

  friend bool operator==(const Journal&, const Journal&) = default;
};
std::string JournalToJson(const Journal& journal);
// Nullopt for anything that isn't a journal this version wrote.
std::optional<Journal> JournalFromJson(std::string_view json);

// The ids of `host_extensions` (on in the host) that are on in `container`.
std::vector<std::string> ExtensionsOnIn(
    const Container& container,
    const std::vector<std::string>& host_extensions);

// --- From containers to profiles ---

// The migrated containers: Serialize()d container → profile folder.
using ContainerProfiles = std::map<std::string, std::string>;

// prefs::kProfileMigration's containers; and adds one.
ContainerProfiles MigratedContainers(const base::DictValue& migration);
void AddMigratedContainer(base::DictValue& migration,
                          std::string_view container,
                          std::string_view dir);

// The profile a restored tab with the Koan session data `data` is in: its
// kTabProfileKey, else the profile its migrated container became, else
// empty (Default).
std::string ProfileOfTabData(const std::map<std::string, std::string>& data,
                             const ContainerProfiles& migrated);

// Rewrites a tab's Koan session data from a migrated container to its
// profile: the tab's container becomes its profile (kTabProfileKey), and its
// Space's container its Space's profile. Returns whether it changed.
bool MapTabData(std::map<std::string, std::string>& data,
                const ContainerProfiles& migrated);

// The host's own prefs. Each returns whether it changed anything.
// prefs::kUserContainers: the migrated containers leave the list.
bool RemoveMigratedContainers(base::ListValue& user_containers,
                              const ContainerProfiles& migrated);
// prefs::kWorkspaceList: a Space of a migrated container uses its profile.
bool MapStoredSpaces(base::ListValue& spaces,
                     const ContainerProfiles& migrated);
// prefs::kWindowSyncState: its Spaces and synced tabs, the same.
bool MapWindowSyncState(base::DictValue& state,
                        const ContainerProfiles& migrated);
// prefs::kAutoClosedTabs: each closed tab's session data (MapTabData()).
bool MapClosedTabs(base::ListValue& closed, const ContainerProfiles& migrated);

}  // namespace koan::real_profiles::migration

#endif  // KOAN_BROWSER_PROFILES_KOAN_PROFILE_MIGRATION_LOGIC_H_
