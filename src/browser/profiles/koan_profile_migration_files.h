// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_PROFILES_KOAN_PROFILE_MIGRATION_FILES_H_
#define KOAN_BROWSER_PROFILES_KOAN_PROFILE_MIGRATION_FILES_H_

#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "koan/browser/profiles/koan_profile_migration_logic.h"

// The file moves of the containers' migration to real profiles (#757,
// koan_profile_migration_logic.h), done at startup before any profile loads,
// so nothing has the files open. Each step can run again after a crash at
// any point and ends where an uninterrupted run would have, and each has its
// undo for a rollback. Blocking file IO; unit-tested in
// //koan/test:koan_unittests.
//
// A container's storage partition is "<host>/Storage/ext/<domain>/def", and
// a partition's folder has the layout of a profile's own folder (a profile's
// default partition is the profile folder: Network/Cookies, Local Storage,
// IndexedDB, Service Worker, Session Storage, File System, WebStorage,
// blob_storage, Shared Dictionary, Platform Notifications...), so the
// partition folder becomes the new profile's folder as it is. Its HTTP and
// code caches are in the user cache folder at the same relative path
// (chrome::GetUserCacheDirectory(); the same folder where that is the
// profile's), and move the same way, best effort.
namespace koan::real_profiles::migration {

// The journal, in "User Data": written before anything moves, and read by
// every start until the migration is done.
inline constexpr char kJournalFileName[] = "Koan Profile Migration";
base::FilePath JournalPath(const base::FilePath& user_data_dir);
std::optional<Journal> ReadJournal(const base::FilePath& user_data_dir);
// Atomically, and flushed to disk. False if it couldn't be.
bool WriteJournal(const base::FilePath& user_data_dir, const Journal& journal);
void DeleteJournal(const base::FilePath& user_data_dir);

// The folder of the container partition `domain` in the host's folder.
base::FilePath PartitionDir(const base::FilePath& host_dir,
                            std::string_view domain);

// Moves the partition folder `partition` to `profile_dir`, a profile folder
// that isn't there yet: a rename, or across volumes a copy into a temporary
// folder renamed into place, then the source deleted. Run again, it finishes
// what a crash left: once `profile_dir` is there the move is done (anything
// at `partition` then is left alone); a temporary copy is redone. A
// container that never stored anything has no partition folder:
// `profile_dir` is made empty. False, with nothing changed, if it couldn't.
bool MovePartition(const base::FilePath& partition,
                   const base::FilePath& profile_dir);

// MovePartition()'s undo: `profile_dir` back to `partition`. False if it
// couldn't (then both may be there; nothing is deleted).
bool MovePartitionBack(const base::FilePath& profile_dir,
                       const base::FilePath& partition);

// Best effort: the partition's cache folder to the profile's (deleted if it
// can't be moved: it is only a cache).
void MoveCache(const base::FilePath& partition_cache,
               const base::FilePath& profile_cache);

// A file of the host's that each migrated profile gets a copy of.
struct SharedFile {
  enum class Kind {
    // Copied as it is (Bookmarks).
    kFile,
    // A SQLite database (Login Data): its journal or WAL goes with it and
    // is played back into the copy.
    kDatabase,
    // Web Data: a database, without its sign-in tokens (token_service).
    kWebData,
  };
  base::FilePath::StringType name;
  Kind kind = Kind::kFile;
};

// The host's passwords, autofill and bookmarks (`files`: Login Data, Web
// Data, Bookmarks), copied into `profile_dir`: the user decided
// (2026-12-05) that a migrated profile starts with a copy of them. Each only
// if the profile has none yet, through a temporary name, so a half copy is
// never used. A file the host doesn't have is skipped. False if one couldn't
// be copied.
bool CopySharedData(const base::FilePath& host_dir,
                    const base::FilePath& profile_dir,
                    const std::vector<SharedFile>& files);

// A rollback's undo of CopySharedData() and of the extension storage the
// migration copied for `extension_ids` (importer::CopyExtensionStorage():
// chrome.storage local and sync, the default IndexedDB bucket), so the
// folder is again the partition it was.
void RemoveCopiedData(const base::FilePath& profile_dir,
                      const std::vector<SharedFile>& files,
                      const std::vector<std::string>& extension_ids);

}  // namespace koan::real_profiles::migration

#endif  // KOAN_BROWSER_PROFILES_KOAN_PROFILE_MIGRATION_FILES_H_
