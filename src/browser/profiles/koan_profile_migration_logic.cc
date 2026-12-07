// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/profiles/koan_profile_migration_logic.h"

#include <algorithm>
#include <utility>

#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/strings/strcat.h"
#include "koan/browser/containers/koan_container_extensions.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_container_proxy.h"
#include "koan/browser/containers/koan_partition_domain.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/profiles/koan_profile_list.h"

namespace koan::real_profiles::migration {

namespace {

// The host's containers in its Preferences (prefs::kUserContainers, as JSON
// prefs nest a dotted name).
constexpr char kUserContainersPath[] = "koan.containers.user";
static_assert(std::string_view(kUserContainersPath) ==
              containers::kUserContainersPref);

// The journal's keys.
constexpr char kJournalVersionKey[] = "version";
constexpr char kStageKey[] = "stage";
constexpr char kStageMoving[] = "moving";
constexpr char kStageMoved[] = "moved";
constexpr char kEntriesKey[] = "entries";
constexpr char kContainerKey[] = "container";
constexpr char kDomainKey[] = "domain";
constexpr char kNameKey[] = "name";
constexpr char kColorKey[] = "color";
constexpr char kExtensionsOffKey[] = "extensions_off";
constexpr char kDirKey[] = "dir";
constexpr char kExtensionsKey[] = "extensions";
constexpr char kUBlockOnKey[] = "ublock_on";
constexpr char kProxyKey[] = "proxy";
constexpr char kMigrationVersionKey[] = "migration";

// prefs::kWindowSyncState's lists and their records' keys
// (koan_window_sync_model.cc).
constexpr char kSyncSpacesKey[] = "spaces";
constexpr char kSyncItemsKey[] = "items";
constexpr char kSyncContainerKey[] = "container";
constexpr char kSyncProfileKey[] = "profile";

// A stored tab's or closed tab's session data (koan_stored_tab.cc,
// koan_tab_auto_close.cc).
constexpr char kDataKey[] = "data";
constexpr char kPinnedKey[] = "pinned";

base::ListValue ToList(const auto& strings) {
  base::ListValue list;
  for (const std::string& value : strings) {
    list.Append(value);
  }
  return list;
}

std::vector<std::string> StringsOf(const base::ListValue* list) {
  std::vector<std::string> strings;
  if (!list) {
    return strings;
  }
  for (const base::Value& value : *list) {
    if (value.is_string()) {
      strings.push_back(value.GetString());
    }
  }
  return strings;
}

bool IsColor(int value) {
  return value >= 0 &&
         value < static_cast<int>(tab_groups::TabGroupColorId::kNumEntries);
}

// The profile a migrated container became, or null.
const std::string* ProfileOf(const ContainerProfiles& migrated,
                             std::string_view container) {
  auto it = migrated.find(std::string(container));
  return it == migrated.end() ? nullptr : &it->second;
}

// MapTabData() on a dict of strings (a stored or closed tab's "data").
bool MapDataDict(base::DictValue& dict, const ContainerProfiles& migrated) {
  base::DictValue* data = dict.FindDict(kDataKey);
  if (!data) {
    return false;
  }
  std::map<std::string, std::string> map;
  for (const auto [key, value] : *data) {
    if (value.is_string()) {
      map.emplace(key, value.GetString());
    }
  }
  if (!MapTabData(map, migrated)) {
    return false;
  }
  base::DictValue mapped;
  for (const auto [key, value] : *data) {
    if (!value.is_string()) {
      mapped.Set(key, value.Clone());
    }
  }
  for (const auto& [key, value] : map) {
    mapped.Set(key, value);
  }
  *data = std::move(mapped);
  return true;
}

// A Space record (stored Space, window sync's Space or synced tab) whose
// "container" is a migrated one gets its profile, and no container.
bool MapRecord(base::DictValue& record,
               const ContainerProfiles& migrated,
               std::string_view container_key,
               std::string_view profile_key) {
  const std::string* container = record.FindString(container_key);
  const std::string* profile =
      container ? ProfileOf(migrated, *container) : nullptr;
  if (!profile) {
    return false;
  }
  const std::string dir = *profile;
  record.Set(container_key, std::string());
  record.Set(profile_key, dir);
  return true;
}

}  // namespace

Container::Container() = default;
Container::Container(const Container&) = default;
Container& Container::operator=(const Container&) = default;
Container::Container(Container&&) = default;
Container& Container::operator=(Container&&) = default;
Container::~Container() = default;

HostContainers::HostContainers() = default;
HostContainers::HostContainers(HostContainers&&) = default;
HostContainers& HostContainers::operator=(HostContainers&&) = default;
HostContainers::~HostContainers() = default;

Entry::Entry() = default;
Entry::Entry(const Entry&) = default;
Entry& Entry::operator=(const Entry&) = default;
Entry::Entry(Entry&&) = default;
Entry& Entry::operator=(Entry&&) = default;
Entry::~Entry() = default;

Journal::Journal() = default;
Journal::Journal(const Journal&) = default;
Journal& Journal::operator=(const Journal&) = default;
Journal::Journal(Journal&&) = default;
Journal& Journal::operator=(Journal&&) = default;
Journal::~Journal() = default;

HostContainers ReadHostContainers(std::string_view preferences_json) {
  HostContainers host;
  const std::optional<base::DictValue> preferences =
      base::JSONReader::ReadDict(preferences_json, base::JSON_PARSE_RFC);
  const base::ListValue* list =
      preferences ? preferences->FindListByDottedPath(kUserContainersPath)
                  : nullptr;
  if (!list) {
    return host;
  }
  for (const containers::UserContainer& container :
       containers::ParseUserContainers(*list)) {
    Container migrate;
    migrate.container = containers::Serialize(container.id);
    migrate.domain =
        base::StrCat({containers::kUserPartitionDomainPrefix, container.id.id});
    migrate.name = container.name;
    migrate.color = container.color;
    migrate.extensions_off = containers::ExtensionsOffIn(*list, container.id);
    migrate.proxy = container.proxy;
    host.migrate.push_back(std::move(migrate));
  }
  return host;
}

std::string JournalToJson(const Journal& journal) {
  base::ListValue entries;
  bool proxies = false;
  for (const Entry& entry : journal.entries) {
    base::DictValue dict =
        base::DictValue()
            .Set(kContainerKey, entry.container.container)
            .Set(kDomainKey, entry.container.domain)
            .Set(kNameKey, entry.container.name)
            .Set(kColorKey, static_cast<int>(entry.container.color))
            .Set(kExtensionsOffKey, ToList(entry.container.extensions_off))
            .Set(kDirKey, entry.dir)
            .Set(kExtensionsKey, ToList(entry.extensions))
            .Set(kUBlockOnKey, entry.ublock_on);
    if (entry.container.proxy) {
      dict.Set(kProxyKey,
               containers::ProxySettingToValue(*entry.container.proxy));
      proxies = true;
    }
    entries.Append(std::move(dict));
  }
  return base::WriteJson(
             base::DictValue()
                 .Set(kJournalVersionKey,
                      proxies ? kJournalVersionWithProxies : kJournalVersion)
                 .Set(kMigrationVersionKey, journal.migration_version)
                 .Set(kStageKey, journal.stage == Stage::kMoved ? kStageMoved
                                                                : kStageMoving)
                 .Set(kEntriesKey, std::move(entries)))
      .value_or(std::string());
}

std::optional<Journal> JournalFromJson(std::string_view json) {
  const std::optional<base::DictValue> dict =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  const std::optional<int> version =
      dict ? dict->FindInt(kJournalVersionKey) : std::nullopt;
  if (version != kJournalVersion && version != kJournalVersionWithProxies) {
    return std::nullopt;
  }
  const std::string* stage = dict->FindString(kStageKey);
  const base::ListValue* entries = dict->FindList(kEntriesKey);
  if (!stage || (*stage != kStageMoving && *stage != kStageMoved) || !entries) {
    return std::nullopt;
  }
  // (None in #757's: version 1. One of a later build's isn't acted on.)
  const int migration_version = dict->FindInt(kMigrationVersionKey).value_or(1);
  if (migration_version < 1 || migration_version > kVersion) {
    return std::nullopt;
  }
  Journal journal;
  journal.stage = *stage == kStageMoved ? Stage::kMoved : Stage::kMoving;
  journal.migration_version = migration_version;
  std::set<std::string> dirs;
  std::set<std::string> containers_seen;
  for (const base::Value& value : *entries) {
    const base::DictValue* entry = value.GetIfDict();
    if (!entry) {
      return std::nullopt;
    }
    const std::string* container = entry->FindString(kContainerKey);
    const std::string* domain = entry->FindString(kDomainKey);
    const std::string* name = entry->FindString(kNameKey);
    const std::optional<int> color = entry->FindInt(kColorKey);
    const std::string* dir = entry->FindString(kDirKey);
    // Every folder is one the migration may move into and delete on a
    // rollback: never anything but a plain new profile folder, and the
    // partition a well-formed container's.
    if (!container || !containers::SpaceContainerFromString(*container) ||
        !domain || !containers::IsWellFormedUserPartitionDomain(*domain) ||
        !name || !color || !IsColor(*color) || !dir || !IsProfileDir(*dir) ||
        !dirs.insert(*dir).second ||
        !containers_seen.insert(*container).second) {
      return std::nullopt;
    }
    Entry parsed;
    parsed.container.container = *container;
    parsed.container.domain = *domain;
    parsed.container.name = *name;
    parsed.container.color = static_cast<tab_groups::TabGroupColorId>(*color);
    for (std::string& id : StringsOf(entry->FindList(kExtensionsOffKey))) {
      parsed.container.extensions_off.insert(std::move(id));
    }
    parsed.dir = *dir;
    parsed.extensions = StringsOf(entry->FindList(kExtensionsKey));
    parsed.ublock_on = entry->FindBool(kUBlockOnKey).value_or(true);
    // Never a container's proxy guessed: one the journal has and can't be
    // read is a journal not to act on.
    if (const base::Value* proxy = entry->Find(kProxyKey)) {
      parsed.container.proxy = containers::ProxySettingFromValue(proxy);
      if (!parsed.container.proxy || version != kJournalVersionWithProxies) {
        return std::nullopt;
      }
    }
    journal.entries.push_back(std::move(parsed));
  }
  return journal;
}

std::vector<std::string> ExtensionsOnIn(
    const Container& container,
    const std::vector<std::string>& host_extensions) {
  std::vector<std::string> on;
  for (const std::string& id : host_extensions) {
    if (!container.extensions_off.contains(id) &&
        !std::ranges::contains(on, id)) {
      on.push_back(id);
    }
  }
  return on;
}

ContainerProfiles MigratedContainers(const base::DictValue& migration) {
  ContainerProfiles migrated;
  const base::DictValue* containers = migration.FindDict(kContainersKey);
  if (!containers) {
    return migrated;
  }
  for (const auto [container, dir] : *containers) {
    if (dir.is_string() && IsProfileDir(dir.GetString()) &&
        containers::SpaceContainerFromString(container)) {
      migrated.emplace(container, dir.GetString());
    }
  }
  return migrated;
}

void AddMigratedContainer(base::DictValue& migration,
                          std::string_view container,
                          std::string_view dir) {
  base::DictValue* containers = migration.EnsureDict(kContainersKey);
  containers->Set(container, dir);
}

std::string ProfileOfTabData(const std::map<std::string, std::string>& data,
                             const ContainerProfiles& migrated) {
  if (auto it = data.find(kTabProfileKey); it != data.end()) {
    return it->second;
  }
  auto container = data.find(kTabContainerKey);
  const std::string* profile = container == data.end()
                                   ? nullptr
                                   : ProfileOf(migrated, container->second);
  return profile ? *profile : std::string();
}

bool MapTabData(std::map<std::string, std::string>& data,
                const ContainerProfiles& migrated) {
  bool changed = false;
  if (auto it = data.find(kTabContainerKey); it != data.end()) {
    if (const std::string* profile = ProfileOf(migrated, it->second)) {
      const std::string dir = *profile;
      data.erase(it);
      // A profile it already names wins (ProfileOfTabData()).
      data.try_emplace(kTabProfileKey, dir);
      changed = true;
    }
  }
  if (auto it = data.find(kTabSpaceContainerKey); it != data.end()) {
    if (const std::string* profile = ProfileOf(migrated, it->second)) {
      const std::string dir = *profile;
      it->second = kNoSpaceContainer;
      data[kTabSpaceProfileKey] = dir;
      changed = true;
    }
  }
  return changed;
}

bool RemoveMigratedContainers(base::ListValue& user_containers,
                              const ContainerProfiles& migrated) {
  bool changed = false;
  for (const auto& [container, dir] : migrated) {
    if (const std::optional<containers::ContainerId> id =
            containers::SpaceContainerFromString(container)) {
      changed |= containers::RemoveUserContainer(user_containers, *id);
    }
  }
  return changed;
}

bool MapStoredSpaces(base::ListValue& spaces,
                     const ContainerProfiles& migrated) {
  bool changed = false;
  for (base::Value& value : spaces) {
    base::DictValue* space = value.GetIfDict();
    if (!space) {
      continue;
    }
    const StoredSpaceProfile stored = ReadSpaceProfile(*space);
    if (const std::string* profile = ProfileOf(migrated, stored.container)) {
      const std::string dir = *profile;
      space->Set(kSpaceContainerKey, std::string());
      WriteSpaceProfile(*space, dir);
      changed = true;
    }
    if (base::ListValue* pinned = space->FindList(kPinnedKey)) {
      for (base::Value& tab : *pinned) {
        if (base::DictValue* dict = tab.GetIfDict()) {
          changed |= MapDataDict(*dict, migrated);
        }
      }
    }
  }
  return changed;
}

bool MapWindowSyncState(base::DictValue& state,
                        const ContainerProfiles& migrated) {
  bool changed = false;
  for (const char* key : {kSyncSpacesKey, kSyncItemsKey}) {
    base::ListValue* records = state.FindList(key);
    if (!records) {
      continue;
    }
    for (base::Value& value : *records) {
      if (base::DictValue* record = value.GetIfDict()) {
        changed |=
            MapRecord(*record, migrated, kSyncContainerKey, kSyncProfileKey);
      }
    }
  }
  return changed;
}

bool MapClosedTabs(base::ListValue& closed, const ContainerProfiles& migrated) {
  bool changed = false;
  for (base::Value& value : closed) {
    if (base::DictValue* tab = value.GetIfDict()) {
      changed |= MapDataDict(*tab, migrated);
    }
  }
  return changed;
}

}  // namespace koan::real_profiles::migration
