// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_site_storage_staging.h"

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>
#include <utility>

#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "base/values.h"

namespace koan::importer {

namespace {

constexpr char kManifestFile[] = "staged.json";
// Beside the staging, in the profile's folder: what the last swaps
// replaced, and whether a start since has been good.
constexpr char kReplacedRecordFile[] = "KoanImportReplaced.json";
constexpr char kReplacedInfix[] = ".replaced-";

// The storage folders a staging may hold (StorageFoldersToCopy()'s,
// koan_chromium_site_data.h; the unit test checks they match): a manifest
// naming anything else is invalid.
constexpr auto kStorageFolders = std::to_array<std::string_view>(
    {"Local Storage", "File System", "IndexedDB", "Service Worker",
     "WebStorage"});

// A manifest or record is a few hundred bytes.
constexpr size_t kMaxJsonBytes = 64 * 1024;

base::FilePath ManifestPath(const base::FilePath& profile_dir) {
  return profile_dir.AppendASCII(kSiteStorageStagingDir)
      .AppendASCII(kManifestFile);
}

base::FilePath RecordPath(const base::FilePath& profile_dir) {
  return profile_dir.AppendASCII(kReplacedRecordFile);
}

// A relative path inside the profile's folder: never absolute, never "..".
bool IsInsideRelative(const base::FilePath& path) {
  return !path.IsAbsolute() && !path.ReferencesParent();
}

bool IsValidSlot(std::string_view slot) {
  return !slot.empty() && slot.size() <= 3 &&
         std::ranges::all_of(slot, base::IsAsciiDigit<char>);
}

std::optional<base::DictValue> ReadJsonFile(const base::FilePath& path) {
  std::string json;
  if (!base::ReadFileToStringWithMaxSize(path, &json, kMaxJsonBytes)) {
    return std::nullopt;
  }
  return base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
}

bool WriteJsonFile(const base::FilePath& path, const base::DictValue& dict) {
  const std::optional<std::string> json = base::WriteJson(dict);
  return json && base::ImportantFileWriter::WriteFileAtomically(path, *json);
}

// The manifest's partitions, or nullopt if anything in it is invalid.
std::optional<std::vector<StagedPartition>> ReadManifest(
    const base::FilePath& profile_dir) {
  const std::optional<base::DictValue> manifest =
      ReadJsonFile(ManifestPath(profile_dir));
  const base::ListValue* list =
      manifest ? manifest->FindList("partitions") : nullptr;
  if (!list) {
    return std::nullopt;
  }
  std::vector<StagedPartition> partitions;
  for (const base::Value& value : *list) {
    const base::DictValue* entry = value.GetIfDict();
    const std::string* partition =
        entry ? entry->FindString("partition") : nullptr;
    const std::string* slot = entry ? entry->FindString("slot") : nullptr;
    const base::ListValue* folders =
        entry ? entry->FindList("folders") : nullptr;
    if (!partition || !slot || !folders || !IsValidSlot(*slot)) {
      return std::nullopt;
    }
    StagedPartition staged{.partition = base::FilePath::FromASCII(*partition),
                           .slot = *slot};
    if (!base::IsStringASCII(*partition) ||
        !IsInsideRelative(staged.partition)) {
      return std::nullopt;
    }
    for (const base::Value& folder : *folders) {
      if (!folder.is_string() ||
          !std::ranges::contains(kStorageFolders, folder.GetString())) {
        return std::nullopt;
      }
      staged.folders.push_back(folder.GetString());
    }
    partitions.push_back(std::move(staged));
  }
  return partitions;
}

// "20261130-153045", UTC.
std::string Stamp(base::Time now) {
  base::Time::Exploded t;
  now.UTCExplode(&t);
  return base::StringPrintf("%04d%02d%02d-%02d%02d%02d", t.year, t.month,
                            t.day_of_month, t.hour, t.minute, t.second);
}

// Appends `replaced` (relative to the profile's folder) to the record, which
// is then not good until the next MarkGoodStart().
void RecordReplaced(const base::FilePath& profile_dir,
                    const std::vector<base::FilePath>& replaced) {
  base::DictValue record =
      ReadJsonFile(RecordPath(profile_dir)).value_or(base::DictValue());
  base::ListValue* list = record.EnsureList("replaced");
  for (const base::FilePath& path : replaced) {
    list->Append(path.AsUTF8Unsafe());
  }
  record.Set("good", false);
  if (!WriteJsonFile(RecordPath(profile_dir), record)) {
    LOG(WARNING) << "Koan import: the replaced site storage isn't recorded; "
                    "it stays in the profile's folder";
  }
}

}  // namespace

base::FilePath StagingSlotDir(const base::FilePath& profile_dir,
                              const std::string& slot) {
  return profile_dir.AppendASCII(kSiteStorageStagingDir).AppendASCII(slot);
}

bool WriteStagingManifest(const base::FilePath& profile_dir,
                          const std::vector<StagedPartition>& partitions) {
  base::ListValue list;
  for (const StagedPartition& staged : partitions) {
    base::ListValue folders;
    for (const std::string& folder : staged.folders) {
      folders.Append(folder);
    }
    list.Append(base::DictValue()
                    .Set("partition", staged.partition.AsUTF8Unsafe())
                    .Set("slot", staged.slot)
                    .Set("folders", std::move(folders)));
  }
  return WriteJsonFile(ManifestPath(profile_dir),
                       base::DictValue().Set("partitions", std::move(list)));
}

bool HasStagingManifest(const base::FilePath& profile_dir) {
  return base::PathExists(ManifestPath(profile_dir));
}

void RemoveStaging(const base::FilePath& profile_dir) {
  base::DeletePathRecursively(profile_dir.AppendASCII(kSiteStorageStagingDir));
}

ApplyStagingResult ApplyStagedSiteStorage(const base::FilePath& profile_dir,
                                          base::Time now) {
  const base::FilePath staging =
      profile_dir.AppendASCII(kSiteStorageStagingDir);
  if (base::IsLink(staging) || !base::DirectoryExists(staging)) {
    return ApplyStagingResult::kNothingStaged;
  }
  if (!HasStagingManifest(profile_dir)) {
    // An import stopped before it finished staging.
    RemoveStaging(profile_dir);
    return ApplyStagingResult::kNothingStaged;
  }
  const std::optional<std::vector<StagedPartition>> partitions =
      ReadManifest(profile_dir);
  // The moves made so far, to undo them if one fails.
  std::vector<std::pair<base::FilePath, base::FilePath>> moves;
  std::vector<base::FilePath> replaced;
  const auto move = [&](const base::FilePath& from, const base::FilePath& to) {
    if (!base::Move(from, to)) {
      return false;
    }
    moves.emplace_back(from, to);
    return true;
  };
  const std::string stamp = Stamp(now);
  bool ok = partitions.has_value();
  for (const StagedPartition& staged :
       partitions.value_or(std::vector<StagedPartition>())) {
    const base::FilePath target = profile_dir.Append(staged.partition);
    if (!ok || !base::CreateDirectory(target)) {
      ok = false;
      break;
    }
    for (const std::string& folder : staged.folders) {
      const base::FilePath from =
          StagingSlotDir(profile_dir, staged.slot).AppendASCII(folder);
      const base::FilePath to = target.AppendASCII(folder);
      const std::string aside_name = folder + kReplacedInfix + stamp;
      if (base::IsLink(from) || !base::DirectoryExists(from)) {
        ok = false;
        break;
      }
      if (base::PathExists(to)) {
        if (!move(to, target.AppendASCII(aside_name))) {
          ok = false;
          break;
        }
        replaced.push_back(staged.partition.AppendASCII(aside_name));
      }
      if (!move(from, to)) {
        ok = false;
        break;
      }
    }
  }
  if (!ok) {
    // Back as they were, newest first.
    for (auto it = moves.rbegin(); it != moves.rend(); ++it) {
      if (!base::Move(it->second, it->first)) {
        LOG(ERROR) << "Koan import: a site storage folder couldn't be moved "
                      "back after a failed swap";
      }
    }
    LOG(WARNING) << "Koan import: the staged site storage couldn't be "
                    "swapped in; the profile's own is kept";
    RemoveStaging(profile_dir);
    return ApplyStagingResult::kFailed;
  }
  if (!replaced.empty()) {
    RecordReplaced(profile_dir, replaced);
  }
  RemoveStaging(profile_dir);
  return ApplyStagingResult::kApplied;
}

std::vector<base::FilePath> TakeReplacedAfterGoodStart(
    const base::FilePath& profile_dir) {
  std::vector<base::FilePath> paths;
  const std::optional<base::DictValue> record =
      ReadJsonFile(RecordPath(profile_dir));
  if (!record || !record->FindBool("good").value_or(false)) {
    return paths;
  }
  if (const base::ListValue* list = record->FindList("replaced")) {
    for (const base::Value& value : *list) {
      const base::FilePath relative =
          value.is_string() ? base::FilePath::FromUTF8Unsafe(value.GetString())
                            : base::FilePath();
      // Only what a swap renamed, inside the profile's folder.
      if (!relative.empty() && IsInsideRelative(relative) &&
          relative.BaseName().AsUTF8Unsafe().find(kReplacedInfix) !=
              std::string::npos) {
        paths.push_back(profile_dir.Append(relative));
      }
    }
  }
  base::DeleteFile(RecordPath(profile_dir));
  return paths;
}

void MarkGoodStart(const base::FilePath& profile_dir) {
  std::optional<base::DictValue> record = ReadJsonFile(RecordPath(profile_dir));
  if (!record || record->FindBool("good").value_or(false)) {
    return;
  }
  record->Set("good", true);
  WriteJsonFile(RecordPath(profile_dir), *record);
}

}  // namespace koan::importer
