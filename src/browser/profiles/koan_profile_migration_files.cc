// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/profiles/koan_profile_migration_files.h"

#include <string_view>

#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "sql/database.h"

namespace koan::real_profiles::migration {

namespace {

// The journal is small; anything bigger isn't one.
constexpr size_t kMaxJournalBytes = 1024 * 1024;

// A folder's temporary copy, beside where it goes.
constexpr char kMovingSuffix[] = ".koan-moving";
// A shared file's temporary copy.
constexpr char kCopySuffix[] = ".koan-copy";

// The files SQLite keeps beside a database.
constexpr const char* kDatabaseSideSuffixes[] = {"-journal", "-wal", "-shm"};

// The sign-in tokens' table in Web Data (TokenServiceTable).
constexpr char kTokenTable[] = "token_service";

// An extension's storage, as importer::CopyExtensionStorage() copies it.
constexpr const char* kExtensionSettingsDirs[] = {"Local Extension Settings",
                                                  "Sync Extension Settings"};
constexpr char kIndexedDbDir[] = "IndexedDB";
// What CopyExtensionStorage() copies into first.
constexpr char kImportPartialSuffix[] = "koan-import";

base::FilePath WithSuffix(const base::FilePath& path, std::string_view suffix) {
  return base::FilePath(path.value() + std::string(suffix));
}

// Moves the folder `from` to `to`, which isn't there: a rename, else (across
// volumes) a copy into "<to>.koan-moving" renamed into place, then `from`
// deleted. `to` is complete once it is there.
bool MoveFolder(const base::FilePath& from, const base::FilePath& to) {
  if (!base::CreateDirectory(to.DirName())) {
    return false;
  }
  if (base::ReplaceFile(from, to, nullptr)) {
    return true;
  }
  const base::FilePath temp = WithSuffix(to, kMovingSuffix);
  base::DeletePathRecursively(temp);
  if (!base::CopyDirectory(from, temp, /*recursive=*/true) ||
      !base::ReplaceFile(temp, to, nullptr)) {
    base::DeletePathRecursively(temp);
    return false;
  }
  // A leftover here is deleted when this runs again (MovePartition()).
  base::DeletePathRecursively(from);
  return true;
}

// Plays a copied database's journal or WAL back into it (SQLite does on the
// first read), and for Web Data drops the sign-in tokens. A database that
// can't be opened is left with its side files, as the host had it.
void PrepareDatabaseCopy(const base::FilePath& copy, SharedFile::Kind kind) {
  if (kind == SharedFile::Kind::kWebData) {
    sql::Database db(sql::Database::Tag("Web"));
    if (db.Open(copy) && db.DoesTableExist(kTokenTable)) {
      if (!db.Execute(base::StrCat({"DELETE FROM ", kTokenTable}))) {
        LOG(WARNING) << "Koan profile migration: sign-in tokens kept";
      }
    }
    return;
  }
  sql::Database db(sql::Database::Tag("Passwords"));
  if (db.Open(copy)) {
    // Any read plays the journal back.
    db.DoesTableExist("meta");
  }
}

bool CopySharedFile(const base::FilePath& host_dir,
                    const base::FilePath& profile_dir,
                    const SharedFile& file) {
  const base::FilePath source = host_dir.Append(file.name);
  const base::FilePath target = profile_dir.Append(file.name);
  if (base::PathExists(target) || !base::PathExists(source)) {
    return true;
  }
  const base::FilePath copy = WithSuffix(target, kCopySuffix);
  const bool database = file.kind != SharedFile::Kind::kFile;
  if (!base::CopyFile(source, copy)) {
    base::DeleteFile(copy);
    return false;
  }
  if (database) {
    for (const char* suffix : kDatabaseSideSuffixes) {
      const base::FilePath side = WithSuffix(source, suffix);
      const base::FilePath side_copy = WithSuffix(copy, suffix);
      base::DeleteFile(side_copy);
      if (base::PathExists(side) && !base::CopyFile(side, side_copy)) {
        base::DeleteFile(copy);
        base::DeleteFile(side_copy);
        return false;
      }
    }
    PrepareDatabaseCopy(copy, file.kind);
    // What is still beside it (an empty journal, or the side files of a
    // database that couldn't be opened) goes with it, first: the database
    // is complete once it is there.
    for (const char* suffix : kDatabaseSideSuffixes) {
      const base::FilePath side_copy = WithSuffix(copy, suffix);
      if (base::PathExists(side_copy) &&
          !base::ReplaceFile(side_copy, WithSuffix(target, suffix), nullptr)) {
        base::DeleteFile(copy);
        return false;
      }
    }
  }
  if (!base::ReplaceFile(copy, target, nullptr)) {
    base::DeleteFile(copy);
    return false;
  }
  return true;
}

void DeleteIfEmpty(const base::FilePath& dir) {
  if (base::IsDirectoryEmpty(dir)) {
    base::DeleteFile(dir);
  }
}

}  // namespace

base::FilePath JournalPath(const base::FilePath& user_data_dir) {
  return user_data_dir.AppendASCII(kJournalFileName);
}

std::optional<Journal> ReadJournal(const base::FilePath& user_data_dir) {
  std::string json;
  if (!base::ReadFileToStringWithMaxSize(JournalPath(user_data_dir), &json,
                                         kMaxJournalBytes)) {
    return std::nullopt;
  }
  return JournalFromJson(json);
}

bool WriteJournal(const base::FilePath& user_data_dir, const Journal& journal) {
  const std::string json = JournalToJson(journal);
  return !json.empty() && base::ImportantFileWriter::WriteFileAtomically(
                              JournalPath(user_data_dir), json);
}

void DeleteJournal(const base::FilePath& user_data_dir) {
  base::DeleteFile(JournalPath(user_data_dir));
}

base::FilePath PartitionDir(const base::FilePath& host_dir,
                            std::string_view domain) {
  return host_dir.AppendASCII("Storage")
      .AppendASCII("ext")
      .AppendASCII(domain)
      .AppendASCII("def");
}

bool MovePartition(const base::FilePath& partition,
                   const base::FilePath& profile_dir) {
  const base::FilePath temp = WithSuffix(profile_dir, kMovingSuffix);
  if (base::PathExists(profile_dir)) {
    // Moved already. A partition folder there now is left alone: a copy's
    // source whose deletion was cut short, or one a run with the flag off
    // made since (no longer reachable once the container leaves the host's
    // list; Chromium's storage partition collection deletes it).
    base::DeletePathRecursively(temp);
    return true;
  }
  base::DeletePathRecursively(temp);
  if (!base::PathExists(partition)) {
    return base::CreateDirectory(profile_dir);
  }
  if (!MoveFolder(partition, profile_dir)) {
    return false;
  }
  // "Storage/ext/<domain>" held only the partition.
  DeleteIfEmpty(partition.DirName());
  return true;
}

bool MovePartitionBack(const base::FilePath& profile_dir,
                       const base::FilePath& partition) {
  base::DeletePathRecursively(WithSuffix(profile_dir, kMovingSuffix));
  if (!base::PathExists(profile_dir)) {
    return true;
  }
  if (base::PathExists(partition)) {
    // Never over the partition: both stay.
    return false;
  }
  // A container that never stored anything had no folder.
  if (base::IsDirectoryEmpty(profile_dir)) {
    return base::DeleteFile(profile_dir);
  }
  return MoveFolder(profile_dir, partition);
}

void MoveCache(const base::FilePath& partition_cache,
               const base::FilePath& profile_cache) {
  if (partition_cache == profile_cache ||
      !base::DirectoryExists(partition_cache)) {
    return;
  }
  if (base::PathExists(profile_cache) ||
      !MoveFolder(partition_cache, profile_cache)) {
    base::DeletePathRecursively(partition_cache);
  }
  DeleteIfEmpty(partition_cache.DirName());
}

bool CopySharedData(const base::FilePath& host_dir,
                    const base::FilePath& profile_dir,
                    const std::vector<SharedFile>& files) {
  if (!base::DirectoryExists(profile_dir)) {
    return false;
  }
  for (const SharedFile& file : files) {
    if (!CopySharedFile(host_dir, profile_dir, file)) {
      LOG(ERROR) << "Koan profile migration: couldn't copy "
                 << base::FilePath(file.name);
      return false;
    }
  }
  return true;
}

void RemoveCopiedData(const base::FilePath& profile_dir,
                      const std::vector<SharedFile>& files,
                      const std::vector<std::string>& extension_ids) {
  for (const SharedFile& file : files) {
    const base::FilePath path = profile_dir.Append(file.name);
    base::DeleteFile(path);
    base::DeleteFile(WithSuffix(path, kCopySuffix));
    for (const char* suffix : kDatabaseSideSuffixes) {
      base::DeleteFile(WithSuffix(path, suffix));
      base::DeleteFile(WithSuffix(WithSuffix(path, kCopySuffix), suffix));
    }
  }
  // Each with the copy's partial folder, if one was left.
  const auto remove = [](const base::FilePath& path) {
    base::DeletePathRecursively(path);
    base::DeletePathRecursively(path.AddExtensionASCII(kImportPartialSuffix));
  };
  for (const std::string& id : extension_ids) {
    for (const char* dir : kExtensionSettingsDirs) {
      remove(profile_dir.AppendASCII(dir).AppendASCII(id));
    }
    for (const char* suffix : {".indexeddb.leveldb", ".indexeddb.blob"}) {
      remove(profile_dir.AppendASCII(kIndexedDbDir)
                 .AppendASCII(
                     base::StrCat({"chrome-extension_", id, "_0", suffix})));
    }
  }
  for (const char* dir : kExtensionSettingsDirs) {
    DeleteIfEmpty(profile_dir.AppendASCII(dir));
  }
  DeleteIfEmpty(profile_dir.AppendASCII(kIndexedDbDir));
}

}  // namespace koan::real_profiles::migration
