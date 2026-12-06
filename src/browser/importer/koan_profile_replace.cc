// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_profile_replace.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/json/values_util.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/strings/stringprintf.h"

namespace koan::importer {

namespace {

// In "User Data", beside the profile folders.
constexpr char kManifestFile[] = "KoanProfileReplace.json";
constexpr char kRecordFile[] = "KoanProfileReplaced.json";
constexpr char kFailureFile[] = "KoanProfileReplaceFailed";
constexpr char kStagedSuffix[] = ".koan-replace";

// The "koan" prefs that are the user's data, not settings: what was in Koan
// before the replace, which the import brings anew. A pref under one of these
// paths goes too.
constexpr std::string_view kDataPrefs[] = {
    "agent_control.saved_containers",
    "command_palette.usage",
    "containers",
    "folders",
    "import.pending_extensions",
    "import.replace_pending",
    "import.replace_started",
    "session",
    "space_routing.external_default",
    "space_routing.routes",
    "tabs.auto_close_notice_time",
    "tabs.auto_closed",
    "ublock_origin.installed",
    "window_sync.state",
    "workspaces.list",
    "workspaces.tint_applied",
};

bool IsDataPref(std::string_view path) {
  for (std::string_view data : kDataPrefs) {
    if (path == data || (path.starts_with(data) && path.size() > data.size() &&
                         path[data.size()] == '.')) {
      return true;
    }
  }
  return false;
}

// `dict` without its data prefs, `prefix` being its own path.
base::DictValue WithoutDataPrefs(const base::DictValue& dict,
                                 const std::string& prefix) {
  base::DictValue kept;
  for (const auto [key, value] : dict) {
    const std::string path =
        prefix.empty() ? key : base::StrCat({prefix, ".", key});
    if (IsDataPref(path)) {
      continue;
    }
    if (value.is_dict()) {
      base::DictValue inner = WithoutDataPrefs(value.GetDict(), path);
      if (!inner.empty()) {
        kept.Set(key, std::move(inner));
      }
      continue;
    }
    kept.Set(key, value.Clone());
  }
  return kept;
}

// A profile folder's name: one plain path component.
bool IsPlainName(std::string_view name) {
  return !name.empty() && name != "." && name != ".." &&
         name.find('/') == std::string_view::npos &&
         name.find('\\') == std::string_view::npos;
}

std::optional<base::DictValue> ReadDictFile(const base::FilePath& path) {
  std::string json;
  if (!base::ReadFileToStringWithMaxSize(path, &json, 64 * 1024)) {
    return std::nullopt;
  }
  return base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
}

bool WriteDictFile(const base::FilePath& path, const base::DictValue& dict) {
  std::optional<std::string> json = base::WriteJson(dict);
  return json && base::ImportantFileWriter::WriteFileAtomically(path, *json);
}

// "<profile>.replaced-<UTC date and time>", unused.
// Whether `path` is a folder a replace of `profile` kept: in "User Data",
// named "<profile>.replaced-...".
bool IsReplacedFolderOf(const base::FilePath& user_data_dir,
                        const base::FilePath& path,
                        std::string_view profile) {
  return path.DirName() == user_data_dir &&
         path.BaseName().value().starts_with(
             base::StrCat({profile, ".replaced-"}));
}

base::FilePath ReplacedDir(const base::FilePath& user_data_dir,
                           std::string_view profile,
                           base::Time now) {
  base::Time::Exploded t;
  now.UTCExplode(&t);
  const std::string stem = base::StringPrintf(
      "%.*s.replaced-%04d%02d%02d-%02d%02d%02d",
      static_cast<int>(profile.size()), profile.data(), t.year, t.month,
      t.day_of_month, t.hour, t.minute, t.second);
  base::FilePath dir = user_data_dir.AppendASCII(stem);
  for (int i = 2; base::PathExists(dir); ++i) {
    dir =
        user_data_dir.AppendASCII(base::StringPrintf("%s-%d", stem.c_str(), i));
  }
  return dir;
}

// The replaced folders: {"replaced": [{"path", "done"}]}.
base::ListValue ReadRecord(const base::FilePath& user_data_dir) {
  std::optional<base::DictValue> record =
      ReadDictFile(user_data_dir.AppendASCII(kRecordFile));
  base::ListValue* list = record ? record->FindList("replaced") : nullptr;
  return list ? std::move(*list) : base::ListValue();
}

void WriteRecord(const base::FilePath& user_data_dir, base::ListValue list) {
  const base::FilePath file = user_data_dir.AppendASCII(kRecordFile);
  if (list.empty()) {
    base::DeleteFile(file);
    return;
  }
  if (!WriteDictFile(file,
                     base::DictValue().Set("replaced", std::move(list)))) {
    LOG(WARNING) << "Koan replace: can't write its record";
  }
}

}  // namespace

base::FilePath StagedProfileDir(const base::FilePath& user_data_dir,
                                std::string_view profile) {
  return user_data_dir.AppendASCII(base::StrCat({profile, kStagedSuffix}));
}

base::DictValue KeptPreferences(const base::DictValue& prefs) {
  base::DictValue kept;
  if (const base::DictValue* koan = prefs.FindDict("koan")) {
    base::DictValue own = WithoutDataPrefs(*koan, std::string());
    if (!own.empty()) {
      kept.Set("koan", std::move(own));
    }
  }
  return kept;
}

bool WriteProfileReplaceManifest(const base::FilePath& user_data_dir,
                                 std::string_view profile,
                                 base::span<const std::string> others) {
  base::ListValue other_list;
  for (const std::string& other : others) {
    if (!IsPlainName(other) || other == profile ||
        !base::DirectoryExists(StagedProfileDir(user_data_dir, other))) {
      return false;
    }
    other_list.Append(other);
  }
  base::DictValue manifest;
  manifest.Set("profile", profile);
  if (!other_list.empty()) {
    manifest.Set("others", std::move(other_list));
  }
  return IsPlainName(profile) &&
         base::DirectoryExists(StagedProfileDir(user_data_dir, profile)) &&
         WriteDictFile(user_data_dir.AppendASCII(kManifestFile), manifest);
}

namespace {

// The folder an earlier replace of `profile` kept and isn't done with, the
// last one, if it is still there.
std::optional<base::FilePath> RestorableFolderOf(
    const base::FilePath& user_data_dir,
    std::string_view profile) {
  std::optional<base::FilePath> restorable;
  for (const base::Value& entry : ReadRecord(user_data_dir)) {
    const base::DictValue* dict = entry.GetIfDict();
    std::optional<base::FilePath> path =
        dict ? base::ValueToFilePath(dict->Find("path")) : std::nullopt;
    if (path && !dict->FindBool("done").value_or(false) &&
        IsReplacedFolderOf(user_data_dir, *path, profile)) {
      restorable = std::move(path);
    }
  }
  if (!restorable || !base::DirectoryExists(*restorable)) {
    return std::nullopt;
  }
  return restorable;
}

}  // namespace

bool WriteProfileRestoreManifest(const base::FilePath& user_data_dir,
                                 std::string_view profile,
                                 base::span<const std::string> others) {
  if (!IsPlainName(profile)) {
    return false;
  }
  const std::optional<base::FilePath> restorable =
      RestorableFolderOf(user_data_dir, profile);
  if (!restorable) {
    return false;
  }
  base::DictValue manifest;
  manifest.Set("profile", profile);
  manifest.Set("restore", restorable->BaseName().AsUTF8Unsafe());
  base::DictValue other_restores;
  for (const std::string& other : others) {
    if (!IsPlainName(other) || other == profile) {
      continue;
    }
    if (const std::optional<base::FilePath> folder =
            RestorableFolderOf(user_data_dir, other)) {
      other_restores.Set(other, folder->BaseName().AsUTF8Unsafe());
    }
  }
  if (!other_restores.empty()) {
    manifest.Set("others_restore", std::move(other_restores));
  }
  return WriteDictFile(user_data_dir.AppendASCII(kManifestFile), manifest);
}

bool HasProfileReplaceManifest(const base::FilePath& user_data_dir) {
  return base::PathExists(user_data_dir.AppendASCII(kManifestFile));
}

void RemoveProfileReplaceStaging(const base::FilePath& user_data_dir,
                                 std::string_view profile,
                                 base::span<const std::string> others) {
  base::DeleteFile(user_data_dir.AppendASCII(kManifestFile));
  if (IsPlainName(profile)) {
    base::DeletePathRecursively(StagedProfileDir(user_data_dir, profile));
  }
  for (const std::string& other : others) {
    if (IsPlainName(other)) {
      base::DeletePathRecursively(StagedProfileDir(user_data_dir, other));
    }
  }
}

namespace {

// One profile folder's swap: `from` (a staged folder, or for a restore a
// replaced one) takes the place of `profile`'s folder.
struct Swap {
  std::string profile;
  base::FilePath from;
  // Where the profile's own folder went, once moved (none if it had none).
  std::optional<base::FilePath> replaced;
};

// Undoes the swaps made so far, the last first. A profile's own folder that
// can't go back is added to `stranded`, so it stays recorded (restorable).
void UndoSwaps(const base::FilePath& user_data_dir,
               std::vector<Swap>& done,
               std::vector<base::FilePath>& stranded) {
  for (auto it = done.rbegin(); it != done.rend(); ++it) {
    const base::FilePath profile_dir = user_data_dir.AppendASCII(it->profile);
    if (!base::Move(profile_dir, it->from) ||
        (it->replaced && !base::Move(*it->replaced, profile_dir))) {
      LOG(ERROR) << "Koan replace: can't move " << it->profile << " back";
      if (it->replaced && base::DirectoryExists(*it->replaced)) {
        stranded.push_back(*it->replaced);
      }
    }
  }
  done.clear();
}

}  // namespace

ApplyReplaceResult ApplyStagedProfileReplace(
    const base::FilePath& user_data_dir,
    base::Time now) {
  const base::FilePath manifest_file = user_data_dir.AppendASCII(kManifestFile);
  std::optional<base::DictValue> manifest = ReadDictFile(manifest_file);
  if (!manifest) {
    return ApplyReplaceResult::kNothingStaged;
  }
  base::DeleteFile(manifest_file);
  const std::string* profile = manifest->FindString("profile");
  // A restore brings back folders an earlier replace kept.
  const std::string* restore = manifest->FindString("restore");
  // The swaps: the profile's first, then the others'.
  std::vector<Swap> swaps;
  // The staged folders of a replace, removed if it fails (never a restore's
  // folders: they are the user's data).
  std::vector<base::FilePath> staged_dirs;
  bool valid = profile && IsPlainName(*profile);
  // A replace's staged folders, by the manifest's names, before anything
  // is checked: all of them go if it fails.
  if (!restore) {
    if (valid) {
      staged_dirs.push_back(StagedProfileDir(user_data_dir, *profile));
    }
    if (const base::ListValue* others = manifest->FindList("others")) {
      for (const base::Value& other : *others) {
        if (const std::string* name = other.GetIfString();
            name && IsPlainName(*name)) {
          staged_dirs.push_back(StagedProfileDir(user_data_dir, *name));
        }
      }
    }
  }
  if (valid) {
    swaps.push_back({.profile = *profile,
                     .from = restore
                                 ? user_data_dir.AppendASCII(*restore)
                                 : StagedProfileDir(user_data_dir, *profile)});
    valid = !restore ||
            (IsPlainName(*restore) &&
             IsReplacedFolderOf(user_data_dir, swaps[0].from, *profile));
  }
  if (const base::ListValue* others = manifest->FindList("others");
      valid && others && !restore) {
    for (const base::Value& other : *others) {
      const std::string* name = other.GetIfString();
      if (!name || !IsPlainName(*name) || *name == *profile) {
        valid = false;
        break;
      }
      swaps.push_back(
          {.profile = *name, .from = StagedProfileDir(user_data_dir, *name)});
    }
  }
  if (const base::DictValue* others = manifest->FindDict("others_restore");
      valid && others && restore) {
    for (const auto [name, folder] : *others) {
      const std::string* from = folder.GetIfString();
      if (!IsPlainName(name) || name == *profile || !from ||
          !IsPlainName(*from) ||
          !IsReplacedFolderOf(user_data_dir, user_data_dir.AppendASCII(*from),
                              name)) {
        valid = false;
        break;
      }
      swaps.push_back(
          {.profile = name, .from = user_data_dir.AppendASCII(*from)});
    }
  }
  // The profiles' own folders a failed swap couldn't move back: recorded,
  // not done, so a restore finds them and nothing deletes them.
  std::vector<base::FilePath> stranded;
  const auto fail = [&] {
    if (!stranded.empty()) {
      base::ListValue record = ReadRecord(user_data_dir);
      for (const base::FilePath& path : stranded) {
        record.Append(base::DictValue()
                          .Set("path", base::FilePathToValue(path))
                          .Set("done", false));
      }
      WriteRecord(user_data_dir, std::move(record));
    }
    for (const base::FilePath& staged : staged_dirs) {
      base::DeletePathRecursively(staged);
    }
    base::WriteFile(user_data_dir.AppendASCII(kFailureFile), "");
    return ApplyReplaceResult::kFailed;
  };
  if (!valid || swaps.empty() ||
      !base::DirectoryExists(user_data_dir.AppendASCII(swaps[0].profile))) {
    return fail();
  }
  for (const Swap& swap : swaps) {
    if (!base::DirectoryExists(swap.from)) {
      return fail();
    }
  }
  // All or nothing.
  std::vector<Swap> done;
  for (Swap& swap : swaps) {
    const base::FilePath profile_dir = user_data_dir.AppendASCII(swap.profile);
    if (base::DirectoryExists(profile_dir)) {
      const base::FilePath replaced =
          ReplacedDir(user_data_dir, swap.profile, now);
      if (!base::Move(profile_dir, replaced)) {
        UndoSwaps(user_data_dir, done, stranded);
        return fail();
      }
      swap.replaced = replaced;
    }
    if (!base::Move(swap.from, profile_dir)) {
      if (swap.replaced && !base::Move(*swap.replaced, profile_dir)) {
        LOG(ERROR) << "Koan replace: can't move the profile back";
        stranded.push_back(*swap.replaced);
      }
      UndoSwaps(user_data_dir, done, stranded);
      return fail();
    }
    done.push_back(swap);
  }
  base::ListValue record = ReadRecord(user_data_dir);
  for (const Swap& swap : done) {
    if (restore) {
      // The restored folder is the profile again: no longer kept.
      record.EraseIf([&](const base::Value& entry) {
        const base::DictValue* dict = entry.GetIfDict();
        std::optional<base::FilePath> path =
            dict ? base::ValueToFilePath(dict->Find("path")) : std::nullopt;
        return path && *path == swap.from;
      });
    }
    // A restore's fresh profile goes at the next start; a replace's own
    // folder once its import is done.
    if (swap.replaced) {
      record.Append(base::DictValue()
                        .Set("path", base::FilePathToValue(*swap.replaced))
                        .Set("done", restore != nullptr));
    }
  }
  WriteRecord(user_data_dir, std::move(record));
  return ApplyReplaceResult::kApplied;
}

void MarkProfileReplaceDone(const base::FilePath& user_data_dir) {
  base::ListValue record = ReadRecord(user_data_dir);
  for (base::Value& entry : record) {
    if (entry.is_dict()) {
      entry.GetDict().Set("done", true);
    }
  }
  WriteRecord(user_data_dir, std::move(record));
}

std::vector<base::FilePath> TakeReplacedProfilesToDelete(
    const base::FilePath& user_data_dir) {
  std::vector<base::FilePath> to_delete;
  base::ListValue kept;
  for (base::Value& entry : ReadRecord(user_data_dir)) {
    if (!entry.is_dict()) {
      continue;
    }
    std::optional<base::FilePath> path =
        base::ValueToFilePath(entry.GetDict().Find("path"));
    // Only a folder this module made, in "User Data".
    if (!path || path->DirName() != user_data_dir ||
        path->BaseName().value().find(".replaced-") == std::string::npos) {
      continue;
    }
    if (entry.GetDict().FindBool("done").value_or(false)) {
      to_delete.push_back(std::move(*path));
    } else {
      kept.Append(std::move(entry));
    }
  }
  WriteRecord(user_data_dir, std::move(kept));
  return to_delete;
}

bool TakeProfileReplaceFailure(const base::FilePath& user_data_dir) {
  const base::FilePath file = user_data_dir.AppendASCII(kFailureFile);
  if (!base::PathExists(file)) {
    return false;
  }
  base::DeleteFile(file);
  return true;
}

}  // namespace koan::importer
