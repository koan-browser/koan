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
#include "base/memory/weak_ptr.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/values.h"
#include "base/version_info/version_info.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/storage_partition_config.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/importer/koan_chromium_site_data.h"
#include "koan/browser/koan_prefs.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"
#include "net/cookies/cookie_access_result.h"
#include "net/cookies/cookie_inclusion_status.h"
#include "net/cookies/cookie_options.h"
#include "services/network/public/mojom/cookie_manager.mojom.h"
#include "url/gurl.h"

namespace koan::importer {

namespace {

// The folder of `profile`'s partition for `container`, which content makes
// for a named domain without a partition name: Storage/ext/<domain>/def
// (StoragePartitionImplMap::GetStoragePartitionPath(); the browser test
// ImportsSiteDataIntoNewProfiles guards that layout).
base::FilePath PartitionFolder(Profile* profile,
                               const containers::ContainerId& container) {
  return profile->GetPath()
      .AppendASCII("Storage")
      .AppendASCII("ext")
      .AppendASCII(
          containers::PartitionConfigFor(profile, container).partition_domain())
      .AppendASCII("def");
}

// A source profile's site data and where it goes.
struct Target {
  // Its Koan profile, by name; none for Koan's own (the default partition).
  std::string name;
  std::optional<containers::ContainerId> container;
  // A Koan profile made here: its entry for the user's list, added once its
  // storage is copied (from `copy_from` into `copy_to`, if it has any).
  std::optional<base::Value> new_entry;
  base::FilePath copy_from;
  base::FilePath copy_to;
  std::vector<net::CanonicalCookie> cookies;
};

// On the thread pool: the storage copies, each into the folder of a
// container nothing knows of yet.
std::vector<Target> CopyStorage(std::vector<Target> targets) {
  for (const Target& target : targets) {
    if (!target.copy_from.empty() &&
        !CopySiteStorage(target.copy_from, target.copy_to)) {
      LOG(WARNING) << "Koan import: some site storage not copied";
    }
  }
  return targets;
}

// On the UI thread, once the storage is copied: adds the Koan profiles made
// here to the user's list, then sets every target's cookies.
void FinishImport(base::WeakPtr<Profile> profile,
                  base::OnceClosure done,
                  std::vector<Target> targets) {
  if (!profile) {
    std::move(done).Run();
    return;
  }
  {
    ScopedListPrefUpdate update(profile->GetOriginalProfile()->GetPrefs(),
                                prefs::kUserContainers);
    for (Target& target : targets) {
      if (!target.new_entry) {
        continue;
      }
      // One of that name the user made meanwhile is taken instead.
      const std::vector<containers::UserContainer> listed =
          containers::ParseUserContainers(update.Get());
      if (const auto it = std::ranges::find(listed, target.name,
                                            &containers::UserContainer::name);
          it != listed.end()) {
        target.container = it->id;
        continue;
      }
      update.Get().Append(std::move(*target.new_entry));
    }
  }
  base::RepeatingClosure barrier =
      base::BarrierClosure(targets.size(), std::move(done));
  for (Target& target : targets) {
    WriteCookies(target.container ? profile->GetStoragePartition(
                                        containers::PartitionConfigFor(
                                            profile.get(), *target.container))
                                  : profile->GetDefaultStoragePartition(),
                 std::move(target.cookies), barrier);
  }
}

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

void WriteSiteData(Profile* target,
                   ProfileSiteData data,
                   base::OnceClosure done) {
  WriteCookies(target->GetDefaultStoragePartition(), std::move(data.cookies),
               std::move(done));
}

void ImportSiteData(Profile* profile,
                    std::vector<SiteDataImport> imports,
                    base::OnceClosure done) {
  PrefService* prefs = profile->GetOriginalProfile()->GetPrefs();
  const std::vector<containers::UserContainer> listed =
      containers::ParseUserContainers(prefs->GetList(prefs::kUserContainers));
  // The user's list with the Koan profiles made here (so their colours
  // follow one another); they join the real one once their storage is in.
  base::ListValue draft = prefs->GetList(prefs::kUserContainers).Clone();
  std::vector<Target> targets;
  for (SiteDataImport& import : imports) {
    if (import.koan_profile && import.data.cookies.empty() &&
        !import.data.has_storage) {
      continue;
    }
    Target target;
    target.cookies = std::move(import.data.cookies);
    if (import.koan_profile) {
      target.name = base::UTF16ToUTF8(
          base::TrimWhitespace(*import.koan_profile, base::TRIM_ALL));
      const auto mine = std::ranges::find(listed, target.name,
                                          &containers::UserContainer::name);
      const auto earlier =
          std::ranges::find(targets, target.name, &Target::name);
      if (mine != listed.end()) {
        // A profile Koan had: in use, with data of its own.
        VLOG(1) << "Koan import: a profile Koan had gets cookies only";
        target.container = mine->id;
      } else if (earlier != targets.end()) {
        // Two source profiles of one name: the first one's Koan profile.
        target.container = earlier->container;
      } else if (std::optional<containers::UserContainer> added =
                     containers::AddUserContainer(draft,
                                                  *import.koan_profile)) {
        target.container = added->id;
        target.new_entry = draft.back().Clone();
        if (import.data.has_storage) {
          target.copy_from = import.data.source_dir;
          target.copy_to = PartitionFolder(profile, added->id);
        }
      }
      // Else a name Koan can't take: Koan's own, as the Spaces' import does.
    }
    targets.push_back(std::move(target));
  }
  // The copies may be large (Cache Storage): off the UI thread, before
  // anything can open the new profiles (they aren't listed yet) and before
  // the Spaces, whose tabs would.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&CopyStorage, std::move(targets)),
      base::BindOnce(&FinishImport, profile->GetWeakPtr(), std::move(done)));
}

}  // namespace koan::importer
