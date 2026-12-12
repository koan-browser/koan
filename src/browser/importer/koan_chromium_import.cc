// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/importer/koan_chromium_import.h"

#include <iterator>
#include <utility>

#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/memory/scoped_refptr.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/importer/external_process_importer_host.h"
#include "chrome/browser/importer/in_process_importer_bridge.h"
#include "chrome/browser/importer/profile_writer.h"
#include "chrome/browser/profiles/profile.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "koan/browser/importer/koan_chromium_reader.h"

namespace koan::importer {

namespace {

using user_data_importer::ImportedBookmarkEntry;

// The bookmarks of `entries` that `profile` doesn't have yet (by URL). If
// none is new, nothing: empty folders alone would only repeat old ones.
std::vector<ImportedBookmarkEntry> NewBookmarks(
    Profile* profile,
    std::vector<ImportedBookmarkEntry> entries) {
  const bookmarks::BookmarkModel* model =
      BookmarkModelFactory::GetForBrowserContext(profile);
  std::erase_if(entries, [model](const ImportedBookmarkEntry& entry) {
    return !entry.is_folder && model->IsBookmarked(entry.url);
  });
  if (std::ranges::all_of(entries, &ImportedBookmarkEntry::is_folder)) {
    entries.clear();
  }
  return entries;
}

void WriteImport(base::WeakPtr<ExternalProcessImporterHost> host,
                 Profile* profile,
                 scoped_refptr<ProfileWriter> writer,
                 std::u16string browser_name,
                 uint16_t items,
                 ChromiumProfileData data) {
  if (!host) {
    return;  // Cancelled: the host told the dialog and is gone.
  }
  auto bridge =
      base::MakeRefCounted<InProcessImporterBridge>(writer.get(), host);
  if (items & user_data_importer::HISTORY) {
    bridge->NotifyItemStarted(user_data_importer::HISTORY);
    if (!data.history.empty()) {
      // The bridge's only "imported" visit source names Firefox; nothing
      // shows which browser a visit came from.
      bridge->SetHistoryItems(
          data.history, user_data_importer::VISIT_SOURCE_FIREFOX_IMPORTED);
    }
    bridge->NotifyItemEnded(user_data_importer::HISTORY);
  }
  if (items & user_data_importer::FAVORITES) {
    bridge->NotifyItemStarted(user_data_importer::FAVORITES);
    bridge->AddBookmarks(NewBookmarks(profile, std::move(data.bookmarks)),
                         u"Imported from " + browser_name);
    bridge->NotifyItemEnded(user_data_importer::FAVORITES);
  }
  bridge->NotifyEnded();  // The host deletes itself.
}

}  // namespace

void AddChromiumSources(
    std::vector<user_data_importer::SourceProfile>& profiles) {
  std::vector<user_data_importer::SourceProfile> chromium =
      DetectChromiumSources(base::GetHomeDir());
  profiles.insert(profiles.begin(), std::make_move_iterator(chromium.begin()),
                  std::make_move_iterator(chromium.end()));
}

bool MaybeStartChromiumImport(const user_data_importer::SourceProfile& source,
                              uint16_t items,
                              Profile* profile,
                              ProfileWriter* writer,
                              base::WeakPtr<ExternalProcessImporterHost> host) {
  if (!IsChromiumSource(source)) {
    return false;
  }
  items &= source.services_supported;
  host->NotifyImportStarted();
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      // The History copy goes into Koan's profile folder (disk), not /tmp.
      base::BindOnce(&ReadChromiumProfile, source.source_path, items,
                     profile->GetPath()),
      base::BindOnce(&WriteImport, host, profile, base::WrapRefCounted(writer),
                     source.importer_name, items));
  return true;
}

}  // namespace koan::importer
