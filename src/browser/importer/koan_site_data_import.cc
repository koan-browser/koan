// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_site_data_import.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "base/barrier_closure.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/logging.h"
#include "base/memory/ref_counted.h"
#include "base/time/time.h"
#include "base/version_info/version_info.h"
#include "content/public/browser/storage_partition.h"
#include "koan/browser/importer/koan_chromium_site_data.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"
#include "net/cookies/cookie_access_result.h"
#include "net/cookies/cookie_inclusion_status.h"
#include "net/cookies/cookie_options.h"
#include "services/network/public/mojom/cookie_manager.mojom.h"
#include "url/gurl.h"

namespace koan::importer {

namespace {

// How many cookies were set and refused (never their names or values).
struct CookieCounts : base::RefCountedThreadSafe<CookieCounts> {
  int set = 0;
  int refused = 0;

 private:
  friend class base::RefCountedThreadSafe<CookieCounts>;
  ~CookieCounts() = default;
};

// What a call the network service dropped counts as.
net::CookieAccessResult Dropped() {
  net::CookieInclusionStatus status;
  status.AddExclusionReason(
      net::CookieInclusionStatus::ExclusionReason::EXCLUDE_FAILURE_TO_STORE);
  return net::CookieAccessResult(status);
}

}  // namespace

ProfileSiteData::ProfileSiteData() = default;
ProfileSiteData::ProfileSiteData(ProfileSiteData&&) = default;
ProfileSiteData& ProfileSiteData::operator=(ProfileSiteData&&) = default;
ProfileSiteData::~ProfileSiteData() = default;

ProfileSiteData ReadSiteData(const base::FilePath& source_profile_dir,
                             base::span<const PasswordKey> keys) {
  ProfileSiteData data;
  data.source_dir = source_profile_dir;
  data.cookies =
      ReadCookies(CookiesFileOf(source_profile_dir), keys, base::Time::Now());
  // Every folder a source no newer than Koan could give.
  const int any_version = 0;
  data.has_storage = std::ranges::any_of(
      StorageFoldersToCopy(any_version, any_version),
      [&](const std::string& folder) {
        const base::FilePath path = source_profile_dir.AppendASCII(folder);
        return !base::IsLink(path) && base::DirectoryExists(path);
      });
  return data;
}

bool CopySiteStorage(const base::FilePath& source_profile_dir,
                     const base::FilePath& target_dir) {
  const int koan_major = version_info::GetMajorVersionNumberAsInt();
  const std::optional<int> source_major = SourceChromiumMajorVersion(
      source_profile_dir.DirName(), source_profile_dir);
  if (!source_major || *source_major > koan_major) {
    LOG(WARNING) << "Koan import: the browser is newer than Koan (or its "
                    "version is unknown); its IndexedDB, service workers and "
                    "storage buckets not imported";
  }
  std::vector<std::string> folders =
      StorageFoldersToCopy(source_major, koan_major);
  std::erase_if(folders, [&](const std::string& folder) {
    return base::PathExists(target_dir.AppendASCII(folder));
  });
  return CopyStorageFolders(source_profile_dir, target_dir, folders);
}

void WriteCookies(content::StoragePartition* partition,
                  std::vector<net::CanonicalCookie> cookies,
                  base::OnceClosure done) {
  auto counts = base::MakeRefCounted<CookieCounts>();
  base::RepeatingClosure barrier = base::BarrierClosure(
      cookies.size(),
      base::BindOnce(
          [](scoped_refptr<CookieCounts> counts, base::OnceClosure done) {
            VLOG(1) << "Koan import: " << counts->set << " cookies, "
                    << counts->refused << " refused";
            std::move(done).Run();
          },
          counts, std::move(done)));
  network::mojom::CookieManager* cookie_manager =
      partition->GetCookieManagerForBrowserProcess();
  const net::CookieOptions options = net::CookieOptions::MakeAllInclusive();
  for (const net::CanonicalCookie& cookie : cookies) {
    // Run as refused if the network service drops the call (it crashed, the
    // profile went away), so the import still ends.
    cookie_manager->SetCanonicalCookie(
        cookie, CookieSourceUrl(cookie), options,
        mojo::WrapCallbackWithDefaultInvokeIfNotRun(
            base::BindOnce(
                [](scoped_refptr<CookieCounts> counts,
                   base::RepeatingClosure barrier,
                   net::CookieAccessResult result) {
                  if (result.status.IsInclude()) {
                    ++counts->set;
                  } else {
                    ++counts->refused;
                  }
                  barrier.Run();
                },
                counts, barrier),
            Dropped()));
  }
}

}  // namespace koan::importer
