// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_SITE_DATA_H_
#define KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_SITE_DATA_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/time/time.h"
#include "koan/browser/importer/koan_chromium_profile_reader.h"
#include "net/cookies/canonical_cookie.h"

class GURL;

// Staying signed in after an import from another Chromium-based browser
// (#644): its profiles' cookies and site storage. Reading only, from copies
// (the other browser's folder is never written to); blocking file IO, on a
// thread pool sequence. Pure: unit-tested in //koan/test:koan_unittests. The
// browser side, which writes them into Koan's profiles, is
// koan_site_data_import.h.
namespace koan::importer {

// A Chromium profile folder's cookie database: Network/Cookies (since
// Chromium 96), else Cookies.
base::FilePath CookiesFileOf(const base::FilePath& profile_dir);

// The cookies of a cookie database (net/extras/sqlite/
// sqlite_persistent_cookie_store.cc's table, version 18 and later), with
// every field as the browser stored it: creation, expiry, last access and
// update, Secure, HttpOnly, SameSite, priority, partition key (a partitioned
// cookie's top-level site and cross-site ancestor bit), source scheme, port
// and type. An encrypted value is decrypted with `keys` (os_crypt's, as the
// passwords'), and from database version 24 on its SHA-256 of the host key
// (the first 32 bytes) is checked and taken off. Left out: cookies expired at
// `now`, ones that don't decrypt or whose hash doesn't match, and ones
// Chromium wouldn't load (not canonical).
std::vector<net::CanonicalCookie> ReadCookies(
    const base::FilePath& cookies_file,
    base::span<const PasswordKey> keys,
    base::Time now);

// The URL `cookie` is set for (CookieManager::SetCanonicalCookie()'s
// source_url): its domain, without a domain cookie's dot, and its path, over
// https for a Secure cookie or one set over a secure scheme, else http; with
// its source port when that isn't the scheme's default.
GURL CookieSourceUrl(const net::CanonicalCookie& cookie);

// The major Chromium version of the browser that last used `user_data_dir`
// and its profile `profile_dir`: the "Last Version" file Chromium writes in
// "User Data" (downgrade_manager.cc), else the profile's Preferences
// (extensions.last_chrome_version); nullopt if neither says.
std::optional<int> SourceChromiumMajorVersion(
    const base::FilePath& user_data_dir,
    const base::FilePath& profile_dir);

// The site storage folders of a profile, in the layout of a storage
// partition's folder too: Local Storage, IndexedDB, Service Worker (with its
// Cache Storage), File System and WebStorage (the storage buckets and their
// quota database). The ones copied into a new Koan profile: all of them when
// the source browser's major version is known and at most `koan_major`;
// otherwise (a newer browser, whose IndexedDB, service worker and bucket
// schemas Koan may not read) only Local Storage and File System.
std::vector<std::string> StorageFoldersToCopy(
    std::optional<int> source_major_version,
    int koan_major_version);

// Copies `folders` of the profile folder `from` into `to`, keeping their
// layout: folders and regular files only (never a link, a pipe or a device,
// which another browser's folder may hold). A folder `from` hasn't is
// skipped. False if a copy failed.
bool CopyStorageFolders(const base::FilePath& from,
                        const base::FilePath& to,
                        base::span<const std::string> folders);

// The name of the Koan profile that the source profile in folder `dir` (its
// folder name in "User Data") named `name` (Local State's) becomes: its name
// without white space around it, else its folder's. The rule of
// ChromiumProfileSpaces() and ParseArcSpaces() (koan_imported_spaces.h), so
// that its cookies go where its Space's tabs open.
std::u16string KoanProfileName(std::string_view dir, std::u16string_view name);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_CHROMIUM_SITE_DATA_H_
