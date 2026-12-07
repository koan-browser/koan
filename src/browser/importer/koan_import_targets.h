// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_IMPORT_TARGETS_H_
#define KOAN_BROWSER_IMPORTER_KOAN_IMPORT_TARGETS_H_

#include <stdint.h>

#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/functional/callback_forward.h"
#include "base/values.h"

class Profile;

namespace content {
class StoragePartitionConfig;
}  // namespace content

// Where each profile of a Chromium-format import goes (#656, part of #642).
//
// Koan's profiles are the user's containers (Spaces' profiles,
// koan/browser/containers/koan_user_containers.h): storage partitions of the
// one Chromium profile the import runs in. What a Koan profile keeps apart is
// per partition: cookies and site storage (#644), history (each visit tagged
// with its profile, #474), Spaces, Essentials and tabs (#646), and the
// extensions turned off in it (#473). Everything else is the Chromium
// profile's and shared by design: bookmarks, passwords, autofill, search
// engines, site permissions, extensions, settings. Those go into the one
// profile, every source profile's, deduplicated.
//
// An import of several source profiles ("All profiles" of a Chromium
// browser) or of Arc's (whose Spaces have profiles) sends each source
// profile's per-profile data to its Koan profile, KoanProfileOf()
// (koan_imported_spaces.h): the Koan profile named after it, made by the
// import or reused if the user has one of that name; Arc's main profile is
// Koan's Default. Any other import goes to Koan's Default.
//
// The items plug in with:
// - Read<Item>(const base::FilePath& source_profile_dir, ...) on the thread
//   pool, read-only on the source (copies of its files);
// - Write<Item>(Profile* profile, const ImportTarget& target, const Data&) on
//   the UI thread, for an item kept per Koan profile (into its storage
//   partition, PartitionConfigOf()); Write<Item>(Profile*, const Data&) for
//   a shared one;
// - files that must be in place before a new Koan profile's storage first
//   opens: a step in PrepareNewKoanProfile(). A new Koan profile joins the
//   user's list only after those steps (ListNewKoanProfiles()), so nothing
//   can open it first (#653's order).
//
// With real profiles (#758, features::kKoanRealProfiles,
// koan/browser/profiles/koan_real_profiles.h) a Koan profile is a Chromium
// profile of its own, and everything of a source profile goes into it,
// through upstream's ProfileWriter for that profile: bookmarks, passwords,
// autofill, search engines, history, cookies and site storage, extensions,
// settings. The source's main profile goes to Koan's Default (the host, the
// profile the import runs in); each other one to the Koan profile of its
// name, reused if listed, else made by the import
// (PlanRealProfileTargets()): its folder is filled before it first loads
// (PrepareNewRealProfile()), then it is made (real_profiles::
// CreateProfileAt()). No user container, routing or "Extensions off" list.
namespace koan::importer {

// One Koan profile an import writes into.
struct ImportTarget {
  // Its name (KoanProfileOf()); empty for Koan's Default.
  std::u16string koan_profile;
  // The Koan profile: a Serialize()d saved user container, or empty for
  // Koan's Default (the Chromium profile's default partition), also for a
  // name a container can't take, as the Spaces' import does.
  std::string container;
  // With real profiles (#758): the Koan profile's folder ("Profile N"), or
  // empty for Koan's Default (the host). `container` stays empty.
  std::string profile_dir;
  // Its storage partition's folder (cookies, Local Storage, IndexedDB...):
  // the Chromium profile's own folder for Koan's Default, else
  // <profile>/Storage/ext/koanuser<id>/def (StorageDirOf()).
  base::FilePath storage_dir;
  // Whether this import makes the Koan profile, for the first source profile
  // that goes to it: nothing has opened its storage, so
  // PrepareNewKoanProfile() may put files in `storage_dir`. False for Koan's
  // Default and a profile the user had: their storage may be open.
  bool is_new = false;
};

// The targets of one import, one per source profile, in order.
struct ImportTargets {
  ImportTargets();
  ImportTargets(ImportTargets&&);
  ImportTargets& operator=(ImportTargets&&);
  ~ImportTargets();

  std::vector<ImportTarget> targets;
  // The user's-list entries (prefs::kUserContainers) of the Koan profiles
  // the import makes, which ListNewKoanProfiles() adds.
  std::vector<base::DictValue> new_entries;
};

// On the UI thread: the targets of source profiles that go to
// `koan_profiles` (KoanProfileOf(), in order; empty for Koan's Default) in
// `profile`, the Chromium profile the import runs in. A Koan profile the
// user has (by name) is reused; a missing one gets its id and colour now but
// isn't listed yet. Several source profiles of one name share the first's
// target, new for the first only.
ImportTargets PlanImportTargets(Profile* profile,
                                base::span<const std::u16string> koan_profiles);

// With real profiles (#758), on the UI thread: the targets of source
// profiles that go to `koan_profiles` (as PlanImportTargets()) as real
// profiles. A listed profile of the name is reused; a missing one gets its
// folder now (real_profiles::NextProfileDirCandidate(); `storage_dir` is the
// whole folder) and is made once it is filled. A name a profile can't take
// is Koan's Default's, as the containers' import does. Several source
// profiles of one name share the first's target, new for the first only.
// `default_dir` is the folder of the Koan profile that takes Koan's
// Default's place, or empty for Default itself: an import started from the
// settings page of one of Koan's profiles goes into that profile (#816).
ImportTargets PlanRealProfileTargets(
    base::span<const std::u16string> koan_profiles,
    std::string_view default_dir);

// With real profiles: the profile `target` writes into: its loaded Koan
// profile, `host` for Koan's Default; null if its profile went away.
Profile* TargetProfileOf(Profile* host, const ImportTarget& target);

// With real profiles, on the thread pool: PrepareNewKoanProfile() for the
// folder of a new real profile, `profile_dir`, which nothing has made yet.
// False, with nothing done, if the folder is there already (a leftover:
// another folder must be picked, never someone's files added to).
bool PrepareNewRealProfile(uint16_t items,
                           const base::FilePath& source_profile_dir,
                           const base::FilePath& profile_dir);

// On the UI thread, after the new Koan profiles' pre-open steps: adds them
// to the user's list. One the user made meanwhile under the same name is
// theirs: its targets take it (and are no longer new).
void ListNewKoanProfiles(Profile* profile, ImportTargets& targets);

// On the UI thread, once the import's extensions are installed (#645):
// turns off in each Koan profile of `targets` the extensions that the
// source profiles going there didn't have, `installed` being each source
// profile's ids (ExtensionsOffByProfile()), on top of what is off there
// already. Koan's Default has no such list: every extension stays on there.
void TurnOffMissingExtensions(
    Profile* profile,
    const ImportTargets& targets,
    base::span<const std::set<std::string>> installed);

// The folder of the storage partition of Koan profile `container` in
// `profile` (ImportTarget::storage_dir). Content keeps this layout to itself
// (StoragePartitionImplMap::GetStoragePartitionPath()); the import browser
// test checks it against the partition's GetPath().
base::FilePath StorageDirOf(Profile* profile, const std::string& container);

// The storage partition of `target` in `profile`, for an item that writes
// to it once it is listed (cookies through its cookie manager...).
content::StoragePartitionConfig PartitionConfigOf(Profile* profile,
                                                  const ImportTarget& target);

// The pre-open hook. On the thread pool (blocking file IO allowed), once for
// each new Koan profile (ImportTarget::is_new), after the read and before it
// is listed (ListNewKoanProfiles()) or anything opens its storage: copies
// what `items` asks for from `source_profile_dir` (read-only) into
// `storage_dir`. Site storage (#644: CopySiteStorage()) is copied here; the
// other items that need it add their step (#645 extensions' data).
void PrepareNewKoanProfile(uint16_t items,
                           const base::FilePath& source_profile_dir,
                           const base::FilePath& storage_dir);

// Tests: `observer` is told of each PrepareNewKoanProfile() call, on the
// thread pool, after its steps. A null callback stops it.
void SetPreOpenObserverForTesting(
    base::RepeatingCallback<void(const base::FilePath& source_profile_dir,
                                 const base::FilePath& storage_dir)> observer);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_IMPORT_TARGETS_H_
