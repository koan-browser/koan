// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_SITE_DATA_IMPORT_H_
#define KOAN_BROWSER_IMPORTER_KOAN_SITE_DATA_IMPORT_H_

#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/functional/callback_forward.h"
#include "koan/browser/importer/koan_chromium_profile_reader.h"
#include "net/cookies/canonical_cookie.h"

namespace content {
class StoragePartition;
}  // namespace content

// "Cookies and site data (stay signed in)" (#644, upstream's unused COOKIES
// item): another Chromium-based browser's cookies and site storage, one
// source profile at a time, so the user stays signed in after the import.
// - Cookies go through the target's CookieManager (SetCanonicalCookie()),
//   with every field the source stored (koan_chromium_site_data.h).
// - Site storage (Local Storage, IndexedDB, service workers and their Cache
//   Storage, File System, storage buckets) is copied as folders into a
//   profile (or storage partition) before anything opens it: the only
//   reliable way, as nothing but content reads those databases. One that is
//   open already has data of its own and gets the cookies only (the import
//   dialog says so).
// The per-profile shape is #656's (koan_import_targets.h, which routes it):
// ReadSiteData() for one source profile, CopySiteStorage() in a new Koan
// profile's pre-open step, WriteCookies() into each target's partition.
namespace koan::importer {

// One source profile's cookies and site storage.
struct ProfileSiteData {
  ProfileSiteData();
  ProfileSiteData(ProfileSiteData&&);
  ProfileSiteData& operator=(ProfileSiteData&&);
  ~ProfileSiteData();

  // Its folder, which CopySiteStorage() copies from.
  base::FilePath source_dir;
  std::vector<net::CanonicalCookie> cookies;
  // Whether it has site storage to copy.
  bool has_storage = false;
};

// On the thread pool: the site data of the source profile in
// `source_profile_dir`, its cookies decrypted with `keys`.
ProfileSiteData ReadSiteData(const base::FilePath& source_profile_dir,
                             base::span<const PasswordKey> keys);

// Blocking, before anything opens `target_dir` (a profile's folder, or a
// storage partition's, which has the same layout): copies the site storage
// of the source profile in `source_profile_dir` into it, the folders
// StorageFoldersToCopy() allows for the source's Chromium version against
// Koan's. A folder `target_dir` has already is left as it is. False if a
// copy failed.
bool CopySiteStorage(const base::FilePath& source_profile_dir,
                     const base::FilePath& target_dir);

// On the UI thread: sets `cookies` in `partition`; runs `done` once each is
// set or refused (also when the network service drops the calls).
void WriteCookies(content::StoragePartition* partition,
                  std::vector<net::CanonicalCookie> cookies,
                  base::OnceClosure done);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_SITE_DATA_IMPORT_H_
