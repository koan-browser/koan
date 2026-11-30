// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_import_main_parts.h"

#include <vector>

#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/path_service.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "chrome/browser/chrome_browser_main_extra_parts.h"
#include "chrome/common/chrome_paths.h"
#include "koan/browser/importer/koan_replace_import.h"
#include "koan/browser/importer/koan_site_storage_staging.h"

namespace koan::importer {

namespace {

// The profile folders of "User Data" (its folders: "Default", "Profile 1"...;
// the others hold no staging and no record).
std::vector<base::FilePath> ProfileFolders() {
  std::vector<base::FilePath> folders;
  base::FilePath user_data_dir;
  if (!base::PathService::Get(chrome::DIR_USER_DATA, &user_data_dir)) {
    return folders;
  }
  base::FileEnumerator children(user_data_dir, /*recursive=*/false,
                                base::FileEnumerator::DIRECTORIES);
  for (base::FilePath child = children.Next(); !child.empty();
       child = children.Next()) {
    folders.push_back(child);
  }
  return folders;
}

void DeletePaths(std::vector<base::FilePath> paths) {
  for (const base::FilePath& path : paths) {
    base::DeletePathRecursively(path);
  }
}

void MarkGoodStarts() {
  for (const base::FilePath& folder : ProfileFolders()) {
    MarkGoodStart(folder);
  }
}

class ImportMainParts : public ChromeBrowserMainExtraParts {
 public:
  ImportMainParts() = default;
  ImportMainParts(const ImportMainParts&) = delete;
  ImportMainParts& operator=(const ImportMainParts&) = delete;
  ~ImportMainParts() override = default;

  // ChromeBrowserMainExtraParts:
  void PreProfileInit() override {
    // Before the profile loads: its partitions don't exist yet, and the UI
    // thread may still block (BrowserMainLoop disallows it only after the
    // main parts' PreMainMessageLoopRun(), which creates the profile).
    std::vector<base::FilePath> replaced;
    // A replace (#655) swaps a whole profile folder first, so the loop below
    // sees the profile as it now is.
    base::FilePath user_data_dir;
    if (base::PathService::Get(chrome::DIR_USER_DATA, &user_data_dir)) {
      replaced = ApplyProfileReplaceAtStartup(user_data_dir);
    }
    for (const base::FilePath& folder : ProfileFolders()) {
      for (base::FilePath& path : TakeReplacedAfterGoodStart(folder)) {
        replaced.push_back(std::move(path));
      }
      if (ApplyStagedSiteStorage(folder, base::Time::Now()) ==
          ApplyStagingResult::kApplied) {
        VLOG(1) << "Koan import: staged site storage swapped in";
      }
    }
    if (!replaced.empty()) {
      // Nothing uses them any more: in the background.
      base::ThreadPool::PostTask(
          FROM_HERE,
          {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
           base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
          base::BindOnce(&DeletePaths, std::move(replaced)));
    }
  }

  void PostBrowserStart() override {
    // Small, but it must not be lost: blocks shutdown until done.
    base::ThreadPool::PostTask(
        FROM_HERE,
        {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
         base::TaskShutdownBehavior::BLOCK_SHUTDOWN},
        base::BindOnce(&MarkGoodStarts));
  }
};

}  // namespace

std::unique_ptr<ChromeBrowserMainExtraParts> CreateImportMainParts() {
  return std::make_unique<ImportMainParts>();
}

}  // namespace koan::importer
