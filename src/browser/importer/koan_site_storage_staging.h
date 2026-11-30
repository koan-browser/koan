// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_SITE_STORAGE_STAGING_H_
#define KOAN_BROWSER_IMPORTER_KOAN_SITE_STORAGE_STAGING_H_

#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/time/time.h"

// Site storage swapped in at the next start (#661): a storage partition that
// is open (Koan's own profile, always) can't take another browser's Local
// Storage, IndexedDB... while it runs, so an import stages them in the
// profile's folder, and the next start moves them into place before the
// profile, and so its partitions, are created (koan_import_main_parts.h).
// The partition's own folders are kept beside them, renamed
// "<name>.replaced-<date>", until the start after a good one (one that got as
// far as opening its windows); then they are deleted. The swap is all or
// nothing: if a move fails, the ones made are moved back.
//
// Blocking file IO, on a thread pool sequence or at startup before the
// profile loads. Pure: unit-tested in //koan/test:koan_unittests. The import
// side, which stages, is koan_site_data_import.h.
namespace koan::importer {

// The folder the staged storage is in, in a profile's folder.
inline constexpr char kSiteStorageStagingDir[] = "KoanImportStaging";

// A partition's staged storage: `partition` is the partition's folder
// relative to the profile's (empty for the profile's default partition, the
// profile's folder itself; "Storage/ext/<domain>/def" for a container's), and
// `folders` the storage folders staged for it, in StagingSlotDir(`slot`).
struct StagedPartition {
  base::FilePath partition;
  std::string slot;
  std::vector<std::string> folders;
};

// The folder `slot`'s storage is staged in, in profile folder `profile_dir`.
base::FilePath StagingSlotDir(const base::FilePath& profile_dir,
                              const std::string& slot);

// Writes the staging's manifest, last, once its slots are filled: until it
// is there, a start ignores (and removes) the staging. False if it can't be
// written.
bool WriteStagingManifest(const base::FilePath& profile_dir,
                          const std::vector<StagedPartition>& partitions);

// Whether `profile_dir` has staged storage (a manifest).
bool HasStagingManifest(const base::FilePath& profile_dir);

// Removes `profile_dir`'s staging, manifest and all.
void RemoveStaging(const base::FilePath& profile_dir);

enum class ApplyStagingResult {
  // Nothing staged (or a staging without its manifest, removed).
  kNothingStaged,
  // Every staged folder replaced its partition's.
  kApplied,
  // A move failed (or the manifest was invalid): the partitions are as they
  // were.
  kFailed,
};

// At startup, before the profile in `profile_dir` loads: replaces each staged
// partition's storage folders with the staged ones, keeping the partition's
// own as "<name>.replaced-<date of `now`>" (recorded, for
// TakeReplacedAfterGoodStart()). All or nothing. The staging is removed
// either way, so a failure isn't tried at every start.
ApplyStagingResult ApplyStagedSiteStorage(const base::FilePath& profile_dir,
                                          base::Time now);

// At startup, before ApplyStagedSiteStorage(): the folders an earlier swap
// replaced, once a start after it was good (MarkGoodStart()), for the caller
// to delete; their record is removed. Empty while no good start has been.
std::vector<base::FilePath> TakeReplacedAfterGoodStart(
    const base::FilePath& profile_dir);

// Once a start has opened its windows: the folders the last swap replaced
// may go at the next start.
void MarkGoodStart(const base::FilePath& profile_dir);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_SITE_STORAGE_STAGING_H_
