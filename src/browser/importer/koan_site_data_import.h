// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_IMPORTER_KOAN_SITE_DATA_IMPORT_H_
#define KOAN_BROWSER_IMPORTER_KOAN_SITE_DATA_IMPORT_H_

#include <optional>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/functional/callback_forward.h"
#include "koan/browser/importer/koan_chromium_profile_reader.h"
#include "net/cookies/canonical_cookie.h"

class Profile;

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
// The per-profile shape is #656's: ReadSiteData() for one source profile,
// WriteSiteData() into one target, CopySiteStorage() for a target's
// pre-open step. ImportSiteData() routes "All profiles" to Koan's profiles
// (user containers) until #656 routes every item.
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

// On the UI thread: writes `data` into `target`, a profile that is open (its
// default partition): the cookies only, since its storage is in use.
void WriteSiteData(Profile* target,
                   ProfileSiteData data,
                   base::OnceClosure done);

// A source profile's site data and the Koan profile it goes to, by name
// (KoanProfileName()): the user container of that name, made if missing;
// nullopt for Koan's own (`profile`'s default partition).
struct SiteDataImport {
  std::optional<std::u16string> koan_profile;
  ProfileSiteData data;
};

// On the UI thread, before the Spaces of the same import (which then find
// the Koan profiles by name): writes each of `imports` into its Koan
// profile in `profile`. A Koan profile made here gets its storage copied
// (CopySiteStorage(), on the thread pool) before it is added to the user's
// list, so nothing can open it first; then every one gets its cookies. A
// source profile with neither cookies nor storage makes no Koan profile.
// Runs `done` at the end, or at once if `profile` goes away.
void ImportSiteData(Profile* profile,
                    std::vector<SiteDataImport> imports,
                    base::OnceClosure done);

}  // namespace koan::importer

#endif  // KOAN_BROWSER_IMPORTER_KOAN_SITE_DATA_IMPORT_H_
