// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_EXTENSION_IMPORT_H_
#define KOAN_BROWSER_IMPORTER_KOAN_EXTENSION_IMPORT_H_

#include <stddef.h>

#include <string>
#include <vector>

#include "base/functional/callback_forward.h"
#include "koan/browser/importer/koan_imported_extensions.h"

class Profile;

// The install side of the "Extensions and their settings" import (#645):
// another Chromium-based browser's extensions (koan_imported_extensions.h)
// installed in a Koan profile, with no prompt (the user accepted their
// permissions in that browser) and with the same ids, so their data fits.
// Each one, in turn:
// - its storage is copied from the source profile first (chrome.storage
//   local and sync, IndexedDB), while nothing has it open;
// - its CRX is downloaded from the Chrome Web Store (the same request as
//   upstream's WebstoreInstaller, honouring --apps-gallery-download-url and
//   --apps-gallery-update-url) and installed by upstream's CrxInstaller as a
//   silent store install that grants its permissions, as
//   WebstoreInstallWithPrompt does once its prompt is accepted;
// - then it gets its state: off if the user had turned it off, Incognito and
//   file URL access, site access "on click" with the sites granted, its
//   toolbar pin (the source's order).
// One already in Koan is left as it is. uBlock Origin (either of its ids) is
// never installed: its settings, as a uBO backup, are restored into Koan's
// built-in one (kUBlockOriginId) as uBO's own restore does, while it is
// stopped. Those that can't be fetched now (offline, or no built-in uBO yet)
// are kept in prefs::kImportPendingExtensions and tried again at Koan's next
// start (ResumeExtensionImport()).
namespace koan::importer {

// How an import of extensions went, for its summary
// (ExtensionImportSummary()).
struct ExtensionImportResult {
  ExtensionImportResult();
  ExtensionImportResult(ExtensionImportResult&&);
  ExtensionImportResult& operator=(ExtensionImportResult&&);
  ~ExtensionImportResult();

  // The ids brought: installed now, already in Koan, or Koan's uBlock Origin
  // given the source's settings. Each once: the summary counts them (#696).
  std::vector<std::string> brought_ids;
  // The ids this import installed (not those Koan had): what
  // TurnOffMissingExtensions() may turn off in a Koan profile.
  std::vector<std::string> installed_ids;
  // Names: still to come (tried again at the next start).
  std::vector<std::string> pending;
  // Names: not in the Chrome Web Store (unpacked, another store...).
  std::vector<std::string> not_in_store;
  // "Name (why)": not brought for another reason (the install failed,
  // Koan's uBlock Origin was removed or has the user's own settings, kept
  // for later too long).
  std::vector<std::string> not_brought;
  // Names: those whose tabs opened on install were closed (#697).
  std::vector<std::string> welcome_closed;
};

using ExtensionImportDone = base::OnceCallback<void(ExtensionImportResult)>;

// The import's Write step (#656's interface; the Read step is
// ReadExtensions()): installs and sets up one source profile's `extensions`
// (`browser_name`'s) in `target` (not off the record), then runs `done`, on
// the UI thread, once each is installed, kept for later or given up (at once
// for an off-the-record profile, which has none); not if `target` goes away
// first. Several source profiles' go one after another (each waits for the
// last's `done`), never merged.
void WriteExtensions(Profile* target,
                     ImportedExtensions extensions,
                     const std::string& browser_name,
                     ExtensionImportDone done);

// Once per run of Koan and profile (a window's start calls it): installs the
// extensions an earlier import left pending, once the extension system is
// ready, and drops those kept past kPendingExtensionExpiry. A kept uBlock
// Origin backup is restored only into an untouched Koan uBO
// (IsUntouchedUBlock()). `done` runs only when there were any.
void ResumeExtensionImport(Profile* profile, ExtensionImportDone done);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_EXTENSION_IMPORT_H_
