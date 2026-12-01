// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_one_click_import.h"

#include <utility>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "build/build_config.h"
#include "chrome/browser/importer/external_process_importer_host.h"
#include "chrome/browser/importer/profile_writer.h"
#include "chrome/browser/profiles/profile.h"
#include "koan/browser/importer/koan_import_platform.h"
#include "koan/browser/importer/koan_import_sources.h"
#include "koan/browser/importer/koan_site_storage_restart.h"
#include "koan/browser/importer/koan_source_in_use.h"

namespace koan::importer {

bool IsSourceRunning(const user_data_importer::SourceProfile& source) {
  if (!IsChromiumProfileSource(source)) {
    return false;
  }
#if BUILDFLAG(IS_MAC)
  // macOS: the app, by its bundle id (a test's fixture folder has none).
  if (!HasTestRoot()) {
    const KnownBrowser* browser = FindBrowser(SearchRoot(), source.source_path);
    return browser && !browser->bundle_id.empty() &&
           IsAppRunning(browser->bundle_id);
  }
#endif
  return IsChromiumUserDataInUse(IsAllProfilesPath(source.source_path)
                                     ? source.source_path
                                     : source.source_path.DirName());
}

bool NeedsRestartToFinishImport(Profile* profile) {
  return HasStagedSiteStorage(profile);
}

OneClickImport::OneClickImport(Profile* profile,
                               user_data_importer::SourceProfile source,
                               uint16_t items,
                               gfx::NativeWindow parent_window,
                               bool stage_site_storage,
                               base::RepeatingClosure on_changed)
    : profile_(profile),
      source_(std::move(source)),
      items_(items),
      parent_window_(parent_window),
      stage_site_storage_(stage_site_storage),
      on_changed_(std::move(on_changed)) {}

OneClickImport::~OneClickImport() {
  // An import already running finishes on its own, as Chromium's import
  // dialog lets it when it closes.
  if (host_) {
    host_->set_observer(nullptr);
  }
}

void OneClickImport::Start() {
  CheckSource();
}

void OneClickImport::CheckSource() {
  // Reading another browser's folder never blocks shutdown.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
      base::BindOnce(&IsSourceRunning, source_),
      base::BindOnce(&OneClickImport::OnSourceChecked,
                     weak_factory_.GetWeakPtr()));
}

void OneClickImport::OnSourceChecked(bool running) {
  if (!running) {
    StartImport();
    return;
  }
  // "Quit Helium to continue": the import starts by itself once it has.
  SetState(State::kWaitingForQuit);
  poll_timer_.Start(
      FROM_HERE, kPollInterval,
      base::BindOnce(&OneClickImport::CheckSource, weak_factory_.GetWeakPtr()));
}

void OneClickImport::StartImport() {
  SetState(State::kImporting);
  // As Chromium's import dialog starts one (ImportDataHandler).
  host_ = new ExternalProcessImporterHost();
  host_->set_observer(this);
  if (parent_window_) {
    // Upstream's "close Firefox" dialog, for a Firefox-based browser.
    host_->set_parent_window(parent_window_);
  }
  host_->StartImportSettings(source_, profile_, items_,
                             new ProfileWriter(profile_));
}

void OneClickImport::SetState(State state) {
  if (std::exchange(state_, state) != state) {
    on_changed_.Run();
  }
}

OneClickImport::ItemState OneClickImport::item_state(uint16_t bit) const {
  if (state_ == State::kFinishing || state_ == State::kDone || (ended_ & bit)) {
    return ItemState::kDone;
  }
  return started_ & bit ? ItemState::kActive : ItemState::kPending;
}

void OneClickImport::ImportStarted() {}

void OneClickImport::ImportItemStarted(user_data_importer::ImportItem item) {
  started_ = static_cast<uint16_t>(started_ | item);
  on_changed_.Run();
}

void OneClickImport::ImportItemEnded(user_data_importer::ImportItem item) {
  ended_ = static_cast<uint16_t>(ended_ | item);
  on_changed_.Run();
}

void OneClickImport::ImportEnded() {
  // (The host deletes itself next.)
  host_->set_observer(nullptr);
  host_ = nullptr;
  if (!stage_site_storage_ || ended_ == 0 ||
      !(items_ & user_data_importer::COOKIES)) {
    SetState(State::kDone);
    return;
  }
  // The browser has quit: its Local Storage, IndexedDB... can be copied.
  SetState(State::kFinishing);
  StageSiteStorageForRestart(
      profile_, source_,
      base::BindOnce(&OneClickImport::OnSiteStorageStaged,
                     weak_factory_.GetWeakPtr()));
}

void OneClickImport::OnSiteStorageStaged(bool staged) {
  SetState(State::kDone);
}

}  // namespace koan::importer
