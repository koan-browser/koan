// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_READER_H_
#define KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_READER_H_

#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "components/user_data_importer/common/imported_bookmark_entry.h"
#include "components/user_data_importer/common/importer_data_types.h"
#include "components/user_data_importer/common/importer_url_row.h"

// Reads another Chromium-based browser's profile (Chrome, Chromium, Brave,
// Helium, Vivaldi, Edge) into the importer's types: its Bookmarks JSON and
// its History SQLite file, read from a copy because the browser may be
// running. Blocking file IO; pure otherwise, unit-tested in
// koan_chromium_import_unittests. Chromium has no importer for these
// browsers (ImporterList: Firefox, Safari, IE/Edge-legacy, a bookmarks file).
// Note: .agents/notes/features/importer.md
namespace koan::importer {

// A browser Koan looks for, and where its "User Data" folder is under the
// home folder.
struct KnownChromiumBrowser {
  std::u16string_view name;
  std::string_view data_dir;
};

// Every browser and folder looked in, in the order listed. On Linux: the
// native package's folder under ~/.config, then its Flatpak's (Koan's own
// Flatpak may read exactly these, read-only: flatpak/dev.koan.Koan.yml,
// scripts/tests/test_flatpak_import_paths.py).
base::span<const KnownChromiumBrowser> KnownChromiumBrowsers();

// A profile folder of a "User Data" folder, and its name there.
struct ChromiumProfileDir {
  std::string dir;
  std::u16string name;
};

// The profiles a "Local State" file lists: the last used first, then in
// profiles_order, then the rest by folder name. Without a profile list,
// "Default".
std::vector<ChromiumProfileDir> ParseLocalState(std::string_view json);

// The sources under `home`: one per profile that has a Bookmarks or History
// file, offering what it has (FAVORITES, HISTORY; never passwords, which
// need the browser's keyring secret). A browser with one such profile is
// listed without a profile name, as Chromium lists Firefox; a browser found
// in two folders (native and Flatpak) gets " (Flatpak)" on the second.
// importer_type is TYPE_UNKNOWN, which no upstream source has
// (IsChromiumSource()).
std::vector<user_data_importer::SourceProfile> DetectChromiumSources(
    const base::FilePath& home);

// Whether `source` is one DetectChromiumSources() made.
bool IsChromiumSource(const user_data_importer::SourceProfile& source);

// The bookmarks of a Bookmarks JSON file, for ProfileWriter::AddBookmarks():
// the bookmarks bar's marked in_toolbar under "Bookmarks bar" (which the
// writer drops when it fills an empty bar), "Other bookmarks" without a
// folder of its own (straight into the "Imported from" folder), "Mobile
// bookmarks" in a folder of that name. Folders keep their nesting; empty
// folders come too. Pages Koan can't open (javascript:, invalid) are left
// out.
std::vector<user_data_importer::ImportedBookmarkEntry> ParseBookmarksJson(
    std::string_view json);

// The pages of a History file (http, https, ftp and file URLs that have a
// visit time), read from a copy of it and its journal or WAL, made in a
// temporary folder in `temp_parent` and deleted afterwards; the original is
// never opened. Empty if it can't be read, is a symbolic link or is over
// 2 GiB; a file that is there but refused is logged by its base name.
std::vector<user_data_importer::ImporterURLRow> ReadHistory(
    const base::FilePath& history_file,
    const base::FilePath& temp_parent);

// What an import reads from one profile folder.
struct ChromiumProfileData {
  ChromiumProfileData();
  ChromiumProfileData(ChromiumProfileData&&);
  ChromiumProfileData& operator=(ChromiumProfileData&&);
  ~ChromiumProfileData();

  std::vector<user_data_importer::ImportedBookmarkEntry> bookmarks;
  std::vector<user_data_importer::ImporterURLRow> history;
};

// Reads `items` (FAVORITES, HISTORY) of the profile in `profile_dir`.
// History is copied first, into `temp_parent` (ReadHistory()): it is the
// file a running browser writes most. Before that, deletes the History copies
// earlier imports left in `temp_parent` when Koan was killed or crashed
// during them (folders named ".koan-import-*", nothing else).
ChromiumProfileData ReadChromiumProfile(const base::FilePath& profile_dir,
                                        uint16_t items,
                                        const base::FilePath& temp_parent);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_READER_H_
