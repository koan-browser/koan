// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_ONE_CLICK_IMPORT_H_
#define KOAN_BROWSER_IMPORTER_KOAN_ONE_CLICK_IMPORT_H_

#include <stdint.h>

#include <memory>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "chrome/browser/importer/importer_progress_observer.h"
#include "components/user_data_importer/common/importer_data_types.h"
#include "koan/browser/importer/koan_import_items.h"
#include "ui/gfx/native_ui_types.h"

class ExternalProcessImporterHost;
class Profile;

// The one-click import (#648, part of #642): the user picks a browser and
// presses "Import from Helium"; everything the browser offers comes along,
// with nothing to tick. The welcome's import step drives it
// (koan_welcome_handler.h); #655's "Replace with Helium's data" can run the
// same.
namespace koan::importer {

// Whether `source`'s browser is open (blocking: file IO, or a look at the
// running apps). Chromium-based browsers only: on Linux, and with
// --koan-import-test-root, its "User Data" folder in use
// (koan_source_in_use.h); on macOS, an app with its bundle id running
// (NSRunningApplication). Upstream's Firefox importer has its own lock
// dialog for a Firefox-based browser.
bool IsSourceRunning(const user_data_importer::SourceProfile& source);

// Whether `profile` needs Koan to restart to finish the import just made:
// the site storage of Koan's own, open profile was staged (#661,
// HasStagedSiteStorage()). The welcome then restarts Koan by itself, as its
// last step closes (RestartToFinishImport()).
bool NeedsRestartToFinishImport(Profile* profile);

// Waits for `source`'s browser to quit (IsSourceRunning(), looked at every
// kPollInterval), never quitting or signalling it: `on_waiting` runs once
// the first look finds it open, `on_quit` once it isn't (at once if it never
// was). Deleting it stops the wait.
class SourceQuitWaiter {
 public:
  // How often a browser that is open is looked at again.
  static constexpr base::TimeDelta kPollInterval = base::Seconds(1);

  SourceQuitWaiter(user_data_importer::SourceProfile source,
                   base::OnceClosure on_waiting,
                   base::OnceClosure on_quit);
  SourceQuitWaiter(const SourceQuitWaiter&) = delete;
  SourceQuitWaiter& operator=(const SourceQuitWaiter&) = delete;
  ~SourceQuitWaiter();

 private:
  void Check();
  void OnChecked(bool running);

  const user_data_importer::SourceProfile source_;
  base::OnceClosure on_waiting_;
  base::OnceClosure on_quit_;
  base::OneShotTimer poll_timer_;
  base::WeakPtrFactory<SourceQuitWaiter> weak_factory_{this};
};

// One import from `source` into `profile`: waits while the browser is open
// ("Quit Helium to continue": Koan never quits or signals it), then runs
// Chromium's import (ExternalProcessImporterHost; Koan's own for a
// Chromium-format source, koan_chromium_profile_importer.h), then, with
// `stage_site_storage`, stages the site storage of Koan's own profile for
// the next start ("Finishing…"), reporting each step through `on_changed`.
// Deleting it stops the wait; an import already running finishes on its own.
class OneClickImport : public ::importer::ImporterProgressObserver {
 public:
  enum class State {
    // Looking whether the browser is open.
    kChecking,
    // The browser is open (SourceQuitWaiter).
    kWaitingForQuit,
    kImporting,
    // Imported; the site storage of Koan's own profile is being staged for
    // the next start (`stage_site_storage`, #661).
    kFinishing,
    kDone,
  };
  enum class ItemState { kPending, kActive, kDone };

  OneClickImport(Profile* profile,
                 user_data_importer::SourceProfile source,
                 uint16_t items,
                 gfx::NativeWindow parent_window,
                 bool stage_site_storage,
                 base::RepeatingClosure on_changed);
  OneClickImport(const OneClickImport&) = delete;
  OneClickImport& operator=(const OneClickImport&) = delete;
  ~OneClickImport() override;

  void Start();

  State state() const { return state_; }
  const user_data_importer::SourceProfile& source() const { return source_; }
  uint16_t items() const { return items_; }
  ItemState item_state(uint16_t bit) const;
  // Done, and at least one item came along (as Chromium's import dialog
  // counts it).
  bool succeeded() const { return state_ == State::kDone && ended_ != 0; }

 private:
  void StartImport();
  void OnSiteStorageStaged(bool staged);
  void SetState(State state);

  // ::importer::ImporterProgressObserver:
  void ImportStarted() override;
  void ImportItemStarted(user_data_importer::ImportItem item) override;
  void ImportItemEnded(user_data_importer::ImportItem item) override;
  void ImportEnded() override;

  const raw_ptr<Profile> profile_;
  const user_data_importer::SourceProfile source_;
  const uint16_t items_;
  const gfx::NativeWindow parent_window_;
  // On a first run, where Koan's own storage holds nothing of the user's yet:
  // once imported with cookies and site data, the source's site storage for
  // Koan's own profile is staged for the next start (#661). Never for a
  // profile the user has been using.
  const bool stage_site_storage_;
  const base::RepeatingClosure on_changed_;
  State state_ = State::kChecking;
  // Upstream's items, as the import reports them; Koan's own are done when
  // the import ends.
  uint16_t started_ = 0;
  uint16_t ended_ = 0;
  // While importing; it deletes itself once the import ends.
  raw_ptr<ExternalProcessImporterHost> host_ = nullptr;
  std::unique_ptr<SourceQuitWaiter> waiter_;

  base::WeakPtrFactory<OneClickImport> weak_factory_{this};
};

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_ONE_CLICK_IMPORT_H_
