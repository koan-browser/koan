// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_PROFILE_READER_H_
#define KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_PROFILE_READER_H_

#include <array>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/time/time.h"
#include "components/user_data_importer/common/imported_bookmark_entry.h"
#include "components/user_data_importer/common/importer_data_types.h"
#include "components/user_data_importer/common/importer_url_row.h"
#include "url/gurl.h"

namespace base {
class ScopedTempDir;
}  // namespace base

namespace sql {
class Database;
}  // namespace sql

// Reads another Chromium-based browser's profile folder (Arc, Chrome, Brave,
// Edge...; #348) into the importer's types, for ProfileWriter: Bookmarks
// (and AccountBookmarks) JSON, Arc's StorableSidebar.json, the History and
// Login Data SQLite files (read from a copy, as the browser may hold them).
// Blocking file IO, on a thread pool sequence. Pure: unit-tested in
// //koan/test:koan_unittests.
namespace koan::importer {

// The key that encrypts a Chromium profile's saved passwords on macOS:
// PBKDF2-HMAC-SHA1 of the "<Browser> Safe Storage" keychain secret, salt
// "saltysalt", 1003 rounds, 16 bytes (as os_crypt's keychain key provider).
using SafeStorageKey = std::array<uint8_t, 16>;
SafeStorageKey DeriveSafeStorageKey(std::string_view keychain_secret);
// The same on Linux (#493): 1 round (freedesktop_secret_key_provider.cc,
// posix_key_provider.cc).
SafeStorageKey DeriveLinuxSafeStorageKey(std::string_view secret);

// A key, and the prefix of the saved passwords it encrypts.
struct PasswordKey {
  std::string_view prefix;
  SafeStorageKey key;
};

// The keys of a Chromium profile's passwords on macOS: "v10", from the
// keychain secret.
std::vector<PasswordKey> MacPasswordKeys(std::string_view keychain_secret);
// On Linux: "v10", os_crypt's fixed key (passwords saved without a keyring,
// as with --password-store=basic), and with the browser's keyring secret
// "v11". A Flatpak browser's "v12" (the secret portal's key, bound to its
// app) has none.
std::vector<PasswordKey> LinuxPasswordKeys(
    const std::optional<std::string>& keyring_secret);

// A value os_crypt encrypted with one of `keys` (its prefix + AES-128-CBC
// with a 16-space IV): a saved password, a cookie. Nullopt if it isn't one or
// doesn't decrypt.
std::optional<std::vector<uint8_t>> DecryptSafeStorage(
    base::span<const uint8_t> encrypted,
    base::span<const PasswordKey> keys);

// A saved password's value (the prefix of one of `keys` + AES-128-CBC with a
// 16-space IV, as os_crypt), or nullopt if it isn't one or doesn't decrypt.
std::optional<std::u16string> DecryptPassword(
    base::span<const uint8_t> encrypted,
    base::span<const PasswordKey> keys);

// Opens `file` from a copy in `temp_dir` (with its journal or WAL), which
// `db` then holds: the browser may be running and hold it locked, and the
// source's own files are never written to.
bool OpenCopy(const base::FilePath& file,
              base::ScopedTempDir& temp_dir,
              sql::Database& db);

// Chromium's times: microseconds since 1601 (base::Time's internal value).
base::Time FromChromiumTime(int64_t microseconds);

// The bookmarks of a Bookmarks JSON file: the bookmarks bar's in the
// toolbar, the others under their root's name ("Other bookmarks", "Mobile
// bookmarks"), each with its folders as its path; empty folders too.
std::vector<user_data_importer::ImportedBookmarkEntry> ParseBookmarksJson(
    std::string_view json);

// Arc's pinned tabs of profile `profile_dir_name` (its folder in "User
// Data", "Default" for the main one) from StorableSidebar.json, as
// bookmarks: each Space's pinned tabs in a folder named after the Space
// (Arc's folders inside it), the Favorites (top apps) in "Favorites"
// (ParseArcSpaces(), koan_imported_spaces.h). What the import brings when
// "Spaces and pinned tabs" isn't asked for.
std::vector<user_data_importer::ImportedBookmarkEntry> ParseArcSidebar(
    std::string_view json,
    std::string_view profile_dir_name);

// The pages of a History file, for the history (http, https, ftp and file
// URLs only).
std::vector<user_data_importer::ImporterURLRow> ReadHistory(
    const base::FilePath& history_file);

// The titles a History file has for `urls` (#698), by URL; pages it has no
// title for are left out. One lookup per URL (the urls table's index), not
// the whole table.
std::map<GURL, std::u16string> ReadHistoryTitles(
    const base::FilePath& history_file,
    const std::set<GURL>& urls);

// The saved passwords (and sites never to save for) of a Login Data file,
// decrypted with `keys`. Forms of a scheme the importer can't take (digest,
// federated) and passwords that don't decrypt are left out.
std::vector<user_data_importer::ImportedPasswordForm> ReadLogins(
    const base::FilePath& login_data_file,
    base::span<const PasswordKey> keys);

// The search engines the user added (Settings > Search engines: not the
// browser's own, prepopulated ones, nor those it made from sites visited) of
// a Web Data file's keywords table (#607).
std::vector<user_data_importer::SearchEngineInfo> ReadSearchEngines(
    const base::FilePath& web_data_file);

// A form entry the browser suggests (its autocomplete table), as
// ImporterAutofillFormDataEntry (chrome/common/importer), which this
// target can't depend on.
struct FormEntry {
  std::u16string name;
  std::u16string value;
  int times_used = 0;
  base::Time first_used;
  base::Time last_used;
};

// The form entries of a Web Data file's autofill table (#607). Addresses and
// cards (its other tables) are left out.
std::vector<FormEntry> ReadFormEntries(const base::FilePath& web_data_file);

// Opens a copy of the SQLite file `file` (with its journal or WAL) in
// `temp_dir` as `db`: the browser may be running and hold it locked. For the
// other readers of a profile's files (koan_chromium_site_data.h).
bool OpenDatabaseCopy(const base::FilePath& file,
                      base::ScopedTempDir& temp_dir,
                      sql::Database& db);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_PROFILE_READER_H_
