// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_IMPORT_H_
#define KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_IMPORT_H_

#include <stdint.h>

#include <vector>

#include "base/memory/weak_ptr.h"
#include "components/user_data_importer/common/importer_data_types.h"

class ExternalProcessImporterHost;
class Profile;
class ProfileWriter;

// Import from Chromium-based browsers (Chrome, Chromium, Brave, Helium,
// Vivaldi, Edge) through Chrome's own import dialog: bookmarks and history.
// Two hooks in chrome/browser/importer; everything else (the dialog, its
// items and progress, ProfileWriter) is upstream's.
// Note: .agents/notes/features/importer.md
namespace koan::importer {

// ImporterList's detection (importer_list.cc, on its thread pool sequence):
// puts the profiles of the Chromium-based browsers found in the home folder
// first, so the dialog opens on the browser most switchers come from.
void AddChromiumSources(
    std::vector<user_data_importer::SourceProfile>& profiles);

// ExternalProcessImporterHost::LaunchImportIfReady(), once the bookmarks and
// search engines have loaded, where Chromium would start its utility process:
// for a source AddChromiumSources() listed, reads the profile on the thread
// pool and hands it to `writer` in this process, telling `host` the progress
// as the utility process would, so the dialog works unchanged. Bookmarks
// already in `profile` (by URL) are skipped, so a second import adds only
// what is new. Nothing is written once `host` is gone (cancelled). Returns
// whether it took the import; false for any upstream source.
bool MaybeStartChromiumImport(const user_data_importer::SourceProfile& source,
                              uint16_t items,
                              Profile* profile,
                              ProfileWriter* writer,
                              base::WeakPtr<ExternalProcessImporterHost> host);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_IMPORT_H_
