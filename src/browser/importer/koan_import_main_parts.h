// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_IMPORT_MAIN_PARTS_H_
#define KOAN_BROWSER_IMPORTER_KOAN_IMPORT_MAIN_PARTS_H_

#include <memory>

class ChromeBrowserMainExtraParts;

namespace koan::importer {

// The import's part of the browser's startup (#661), added to Chromium's
// browser main parts (chrome_browser_main.cc hook):
// - PreProfileInit(), before any profile, and so any storage partition, is
//   created (blocking is still allowed there): in each profile folder of
//   "User Data", deletes what an earlier swap replaced once a start after it
//   was good, then swaps in the site storage an import staged
//   (koan_site_storage_staging.h).
// - PostBrowserStart(), once the windows are open: marks the start good.
std::unique_ptr<ChromeBrowserMainExtraParts> CreateImportMainParts();

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_IMPORT_MAIN_PARTS_H_
