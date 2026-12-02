// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_extension_import.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/logging.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/one_shot_event.h"
#include "base/scoped_observation.h"
#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/supports_user_data.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/chrome_switches.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/update_client/update_query_params.h"
#include "content/public/browser/storage_partition.h"
#include "extensions/browser/api/storage/storage_area_namespace.h"
#include "extensions/browser/api/storage/storage_frontend.h"
#include "extensions/browser/crx_installer.h"
#include "extensions/browser/disable_reason.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_registry_observer.h"
#include "extensions/browser/extension_system.h"
#include "extensions/browser/extension_util.h"
#include "extensions/browser/install/crx_install_error.h"
#include "extensions/browser/permissions/scripting_permissions_modifier.h"
#include "extensions/browser/permissions_manager.h"
#include "extensions/common/extension.h"
#include "extensions/common/extension_urls.h"
#include "extensions/common/switches.h"
#include "extensions/common/url_pattern.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/ublock/koan_ublock_ids.h"
#include "net/http/http_response_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "url/gurl.h"

namespace koan::importer {

namespace {

using extensions::Extension;
using extensions::ExtensionRegistry;

// Marks a profile whose pending extensions this run has tried.
constexpr char kResumedKey[] = "koan.extension_import.resumed";

// A CRX from the store is a few MB; uBlock Origin's is under 5.
constexpr int64_t kMaxCrxBytes = 256 * 1024 * 1024;
constexpr base::TimeDelta kDownloadTimeout = base::Minutes(2);
// How long the end waits for reloaded extensions to load again.
constexpr base::TimeDelta kReloadTimeout = base::Seconds(15);

// How long the import waits for Koan's own uBlock Origin, which Koan installs
// as a profile starts (koan_ublock_installer.h): a fresh profile's first
// import (the welcome's, a replace's) can come before it is there.
constexpr base::TimeDelta kUBlockInstallTimeout = base::Seconds(30);

// Whether Koan installs its own uBlock Origin in this run, as
// koan_ublock_installer.cc decides.
bool InstallsBuiltInUBlock() {
  return features::IsBuiltInUBlockOriginEnabled() &&
         !base::CommandLine::ForCurrentProcess()->HasSwitch(
             ::switches::kDisableDefaultApps);
}

// How the uBlock Origin settings Koan restores are named in uBO's settings
// pane ("Last restore: <file>").
constexpr char kRestoreFileSuffix[] = " (imported by Koan)";

const net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("koan_import_extension", R"(
        semantics {
          sender: "Koan import"
          description:
            "Downloads an extension from the Chrome Web Store to install it, "
            "as the import from another browser brings that browser's "
            "extensions."
          trigger:
            "The user imports from another Chromium-based browser with "
            "'Extensions and their settings' ticked, or Koan starts after an "
            "import that couldn't reach the store."
          data:
            "The extension's id and the same installation details as "
            "Chromium's web store installer (version, platform, accepted "
            "CRX formats). No cookies."
          destination: GOOGLE_OWNED_SERVICE
        }
        policy {
          cookies_allowed: NO
          setting:
            "Untick 'Extensions and their settings' in the import dialog."
          policy_exception_justification: "Started by the user's import."
        })");

bool IsUBlock(std::string_view id) {
  return id == kStoreUBlockOriginId || id == kHeliumUBlockOriginId;
}

// The store's download URL for `id`, as upstream's WebstoreInstaller asks
// for it (webstore_installer.cc, GetWebstoreInstallURL()): a test server's
// with --apps-gallery-download-url, else the update URL (which
// --apps-gallery-update-url sets) answering with a redirect to the CRX.
GURL WebstoreDownloadUrl(const std::string& id) {
  const base::CommandLine& command_line =
      *base::CommandLine::ForCurrentProcess();
  if (command_line.HasSwitch(extensions::switches::kAppsGalleryDownloadURL)) {
    std::string url = command_line.GetSwitchValueASCII(
        extensions::switches::kAppsGalleryDownloadURL);
    base::ReplaceFirstSubstringAfterOffset(&url, 0, "%s", id);
    return GURL(url);
  }
  const std::string params =
      base::StrCat({"id=", id, "&installsource=ondemand&uc"});
  return GURL(base::StrCat(
      {extension_urls::GetWebstoreUpdateUrl().spec(), "?response=redirect&",
       update_client::UpdateQueryParams::Get(
           update_client::UpdateQueryParams::CRX),
       "&x=", base::EscapeQueryParamValue(params, /*use_plus=*/true)}));
}

void DeleteFileSoon(const base::FilePath& file) {
  base::ThreadPool::PostTask(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
      base::GetDeleteFileCallback(file));
}

class ResumedMarker : public base::SupportsUserData::Data {};

// One import of extensions, in turn; owns itself until Finish().
class ExtensionImporter : public extensions::ExtensionRegistryObserver {
 public:
  ExtensionImporter(Profile* profile,
                    ImportedExtensions extensions,
                    std::string browser_name,
                    ExtensionImportDone done)
      : profile_(profile->GetWeakPtr()),
        queue_(std::move(extensions.store)),
        ublock_(std::move(extensions.ublock)),
        browser_name_(std::move(browser_name)),
        done_(std::move(done)) {
    result_.not_in_store = std::move(extensions.not_brought);
    for (std::string& name : extensions.expired) {
      result_.not_brought.push_back(
          base::StrCat({name, " (still not there 14 days after the import)"}));
    }
    for (const ImportedExtension& extension : queue_) {
      handled_.insert(extension.id);
    }
    if (ublock_) {
      handled_.insert(ublock_->id);
    }
  }
  ExtensionImporter(const ExtensionImporter&) = delete;
  ExtensionImporter& operator=(const ExtensionImporter&) = delete;
  ~ExtensionImporter() override = default;

  void Start() {
    registry_observation_.Observe(ExtensionRegistry::Get(profile_.get()));
    Next();
  }

 private:
  // The next extension, else uBlock Origin, else the end.
  void Next() {
    Profile* profile = profile_.get();
    if (!profile) {
      delete this;
      return;
    }
    while (next_ < queue_.size()) {
      const ImportedExtension& extension = queue_[next_];
      if (!ExtensionRegistry::Get(profile)->GetInstalledExtension(
              extension.id)) {
        Download();
        return;
      }
      // Already in Koan: left as the user has it.
      Brought(extension.id);
      ++next_;
    }
    RestoreUBlock();
  }

  void Download() {
    auto request = std::make_unique<network::ResourceRequest>();
    request->url = WebstoreDownloadUrl(queue_[next_].id);
    request->credentials_mode = network::mojom::CredentialsMode::kOmit;
    loader_ = network::SimpleURLLoader::Create(std::move(request),
                                               kTrafficAnnotation);
    loader_->SetTimeoutDuration(kDownloadTimeout);
    loader_->DownloadToTempFile(profile_->GetDefaultStoragePartition()
                                    ->GetURLLoaderFactoryForBrowserProcess()
                                    .get(),
                                base::BindOnce(&ExtensionImporter::OnDownloaded,
                                               weak_factory_.GetWeakPtr()),
                                kMaxCrxBytes);
  }

  void OnDownloaded(base::FilePath crx) {
    const network::mojom::URLResponseHead* head = loader_->ResponseInfo();
    const int response_code =
        head && head->headers ? head->headers->response_code() : 0;
    loader_.reset();
    ImportedExtension& extension = queue_[next_];
    // The store has no such item: its update server's "no update" (204),
    // or not found, gone or refused. Anything else (no answer, a timeout,
    // a server error, a cut-off body) is tried again at the next start.
    const bool not_in_store = response_code == 204 || response_code == 403 ||
                              response_code == 404 || response_code == 410;
    if (crx.empty() || not_in_store || !profile_) {
      if (!crx.empty()) {
        DeleteFileSoon(crx);
      }
      if (not_in_store) {
        LOG(WARNING) << "Koan import: " << extension.id
                     << " not in the Chrome Web Store (" << response_code
                     << ")";
        result_.not_in_store.push_back(extension.name);
      } else {
        // Offline, a timeout, a server error: at the next start.
        KeepForLater(std::move(extension));
      }
      ++next_;
      Next();
      return;
    }
    // Its data first, while nothing has it open.
    base::ThreadPool::PostTaskAndReply(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
        base::BindOnce(
            [](const base::FilePath& source, const base::FilePath& target,
               const std::string& id) {
              CopyExtensionStorage(source, target, base::span_from_ref(id));
            },
            extension.profile_dir, profile_->GetPath(), extension.id),
        base::BindOnce(&ExtensionImporter::Install, weak_factory_.GetWeakPtr(),
                       crx));
  }

  // A silent store install with its permissions granted: what upstream's
  // WebstoreInstaller asks of CrxInstaller once the user accepted the
  // prompt (the user accepted them in the other browser).
  void Install(base::FilePath crx) {
    Profile* profile = profile_.get();
    if (!profile) {
      DeleteFileSoon(crx);
      delete this;
      return;
    }
    installer_ = extensions::CrxInstaller::CreateSilent(profile);
    installer_->set_expected_id(queue_[next_].id);
    installer_->set_is_gallery_install(true);
    installer_->set_allow_silent_install(true);
    installer_->set_grant_permissions(true);
    installer_->set_delete_source(true);
    installer_->AddInstallerCallback(base::BindOnce(
        &ExtensionImporter::OnInstalled, weak_factory_.GetWeakPtr()));
    installer_->InstallCrx(crx);
  }

  void OnInstalled(const std::optional<extensions::CrxInstallError>& error) {
    installer_.reset();
    Profile* profile = profile_.get();
    if (!profile) {
      delete this;
      return;
    }
    const ImportedExtension& extension = queue_[next_];
    const Extension* installed =
        ExtensionRegistry::Get(profile)->GetInstalledExtension(extension.id);
    if (error || !installed) {
      LOG(WARNING) << "Koan import: " << extension.id << " not installed"
                   << (error ? ": " + base::UTF16ToUTF8(error->message())
                             : std::string());
      result_.not_brought.push_back(
          base::StrCat({extension.name, " (its install failed)"}));
    } else {
      ApplyState(*installed, extension);
      Brought(extension.id);
      result_.installed_ids.push_back(extension.id);
    }
    ++next_;
    Next();
  }

  // What the user had: site access, Incognito, file URLs, on or off, the
  // pin (all pins together at the end, in order).
  void ApplyState(const Extension& installed,
                  const ImportedExtension& extension) {
    Profile* profile = profile_.get();
    const scoped_refptr<const Extension> ref(&installed);
    if (extension.withhold_hosts &&
        extensions::PermissionsManager::Get(profile)->CanAffectExtension(
            installed)) {
      extensions::ScriptingPermissionsModifier modifier(profile, ref);
      modifier.SetWithholdHostPermissions(true);
      for (const std::string& host : extension.granted_hosts) {
        URLPattern pattern(Extension::kValidHostPermissionSchemes);
        if (pattern.Parse(host) == URLPattern::ParseResult::kSuccess) {
          modifier.GrantHostPermission(pattern, base::DoNothing());
        }
      }
    }
    extensions::ExtensionPrefs* prefs =
        extensions::ExtensionPrefs::Get(profile);
    // Read when the extension loads: a reload applies them.
    bool reload = false;
    if (extension.incognito) {
      prefs->SetIsIncognitoEnabled(extension.id, true);
      reload = true;
    }
    if (extension.file_access) {
      prefs->SetAllowFileAccess(extension.id, true);
      reload = true;
    }
    extensions::ExtensionRegistrar* registrar =
        extensions::ExtensionRegistrar::Get(profile);
    if (!extension.enabled) {
      registrar->DisableExtension(
          extension.id, {extensions::disable_reason::DISABLE_USER_ACTION});
    } else if (reload) {
      // The import ends once it is back (OnExtensionLoaded()).
      reloading_.insert(extension.id);
      registrar->ReloadExtension(extension.id);
    }
    if (extension.pinned) {
      pins_.push_back(extension.id);
    }
  }

  // uBlock Origin: never installed (the store no longer serves it); its
  // backup restored into Koan's built-in one, as uBO's own "Restore from
  // file" does (restoreUserData() in its messaging.js): its storage and
  // filter cache cleared, the backup's settings written, uBO started again,
  // so it rebuilds its filters from the restored lists. Done while uBO is
  // stopped, so nothing it holds in memory is saved over them.
  void RestoreUBlock() {
    Profile* profile = profile_.get();
    if (!ublock_) {
      Finish();
      return;
    }
    // Its storage couldn't be read (or had nothing): Koan's uBO keeps its own.
    if (ublock_->ublock_backup.empty()) {
      LOG(WARNING) << "Koan import: no uBlock Origin settings to restore";
      result_.not_brought.push_back(
          base::StrCat({ublock_->name, " (no settings could be read)"}));
      ublock_.reset();
      Finish();
      return;
    }
    const Extension* ublock =
        ExtensionRegistry::Get(profile)->GetInstalledExtension(kUBlockOriginId);
    if (!ublock) {
      // Koan installed its own here once (koan_ublock_installer.h), so the
      // user removed it: not brought back.
      if (profile->GetPrefs()->GetBoolean(prefs::kUBlockOriginInstalled)) {
        result_.not_brought.push_back(
            base::StrCat({ublock_->name, " (removed from Koan)"}));
        ublock_.reset();
      } else if (!ublock_waited_ && InstallsBuiltInUBlock()) {
        // Not installed yet: Koan is installing it as the profile starts.
        // Restored once it is there (OnExtensionLoaded()), or kept for
        // later if it takes too long.
        ublock_waited_ = true;
        ublock_wait_.Start(FROM_HERE, kUBlockInstallTimeout,
                           base::BindOnce(&ExtensionImporter::RestoreUBlock,
                                          weak_factory_.GetWeakPtr()));
        return;
      } else {
        // Not installed (in time, or Koan runs with --disable-default-apps):
        // kept until it is.
        KeepForLater(std::move(*ublock_));
      }
      Finish();
      return;
    }
    // Settings kept from an earlier import go only into a uBO the user
    // hasn't changed since: never over their own filters, lists or sites.
    if (!ublock_->pending_since.is_null()) {
      std::vector<std::string> keys;
      for (const std::string& key : UBlockStorageKeys()) {
        keys.push_back(key);
      }
      keys.insert(keys.end(), {"dynamicFilteringString", "urlFilteringString",
                               "hostnameSwitchesString"});
      extensions::StorageFrontend::Get(profile)->GetValues(
          base::WrapRefCounted(ublock),
          extensions::StorageAreaNamespace::kLocal, std::move(keys),
          base::BindOnce(&ExtensionImporter::OnUBlockRead,
                         weak_factory_.GetWeakPtr(), ublock->path()));
      return;
    }
    StopAndRestoreUBlock(*ublock);
  }

  // Koan's uBO's storage, then its packaged lists (blocking).
  void OnUBlockRead(base::FilePath ublock_dir,
                    extensions::StorageFrontend::GetResult result) {
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
        base::BindOnce(
            [](const base::FilePath& dir) {
              std::string json;
              if (!base::ReadFileToStringWithMaxSize(
                      dir.AppendASCII("assets").AppendASCII("assets.json"),
                      &json, 4 * 1024 * 1024)) {
                json.clear();
              }
              return json;
            },
            ublock_dir),
        base::BindOnce(
            &ExtensionImporter::OnUBlockChecked, weak_factory_.GetWeakPtr(),
            result.data ? std::move(*result.data) : base::DictValue()));
  }

  void OnUBlockChecked(base::DictValue storage, std::string assets_json) {
    const Extension* ublock = UBlock();
    if (!ublock) {
      return;
    }
    if (!IsUntouchedUBlock(storage, assets_json)) {
      LOG(WARNING) << "Koan import: Koan's uBlock Origin has the user's own "
                      "settings; the imported ones are dropped";
      result_.not_brought.push_back(
          base::StrCat({ublock_->name,
                        " (Koan's has your own settings, kept as they are)"}));
      ublock_.reset();
      Finish();
      return;
    }
    StopAndRestoreUBlock(*ublock);
  }

  void StopAndRestoreUBlock(const Extension& ublock) {
    Profile* profile = profile_.get();
    ublock_enabled_ =
        ExtensionRegistry::Get(profile)->enabled_extensions().Contains(
            kUBlockOriginId);
    if (ublock_enabled_) {
      extensions::ExtensionRegistrar::Get(profile)->DisableExtension(
          kUBlockOriginId, {extensions::disable_reason::DISABLE_RELOAD});
    }
    extensions::StorageFrontend::Get(profile)->Clear(
        base::WrapRefCounted(&ublock), extensions::StorageAreaNamespace::kLocal,
        base::BindOnce(&ExtensionImporter::OnUBlockCleared,
                       weak_factory_.GetWeakPtr()));
  }

  void OnUBlockCleared(extensions::StorageFrontend::ResultStatus status) {
    const Extension* ublock = UBlock();
    if (!ublock) {
      return;
    }
    const std::string restore_file = base::StrCat(
        {browser_name_.empty() ? std::string("Another browser") : browser_name_,
         kRestoreFileSuffix});
    extensions::StorageFrontend::Get(profile_.get())
        ->Set(
            base::WrapRefCounted(ublock),
            extensions::StorageAreaNamespace::kLocal,
            UBlockStorageFromBackup(
                ublock_->ublock_backup, restore_file,
                base::Time::Now().InMillisecondsFSinceUnixEpochIgnoringNull()),
            base::BindOnce(&ExtensionImporter::OnUBlockWritten,
                           weak_factory_.GetWeakPtr()));
  }

  // Its filter cache (uBO's cacheStorage keeps a copy in IndexedDB).
  void OnUBlockWritten(extensions::StorageFrontend::ResultStatus status) {
    const Extension* ublock = UBlock();
    if (!ublock) {
      return;
    }
    if (!status.success) {
      LOG(WARNING) << "Koan import: uBlock Origin's settings not written: "
                   << status.error.value_or(std::string());
    }
    extensions::util::GetStoragePartitionForExtensionId(kUBlockOriginId,
                                                        profile_.get())
        ->ClearDataForOrigin(
            content::StoragePartition::REMOVE_DATA_MASK_INDEXEDDB,
            ublock->url(),
            base::BindOnce(&ExtensionImporter::OnUBlockRestored,
                           weak_factory_.GetWeakPtr()));
  }

  void OnUBlockRestored() {
    const Extension* ublock = UBlock();
    if (!ublock) {
      return;
    }
    Profile* profile = profile_.get();
    if (ublock_enabled_) {
      extensions::ExtensionRegistrar::Get(profile)
          ->RemoveDisableReasonAndMaybeEnable(
              kUBlockOriginId, extensions::disable_reason::DISABLE_RELOAD);
    }
    ublock_->id = kUBlockOriginId;
    ApplyState(*ublock, *ublock_);
    Brought(kUBlockOriginId);
    ublock_.reset();
    Finish();
  }

  // Koan's uBO while the profile lasts, else the end.
  const Extension* UBlock() {
    Profile* profile = profile_.get();
    const Extension* ublock =
        profile ? ExtensionRegistry::Get(profile)->GetInstalledExtension(
                      kUBlockOriginId)
                : nullptr;
    if (!ublock) {
      // Removed meanwhile: not brought.
      if (profile) {
        result_.not_brought.push_back(
            base::StrCat({ublock_->name, " (removed from Koan)"}));
        ublock_.reset();
        Finish();
      } else {
        delete this;
      }
    }
    return ublock;
  }

  void Brought(const std::string& id) {
    if (!std::ranges::contains(result_.brought_ids, id)) {
      result_.brought_ids.push_back(id);
    }
  }

  // Into the pending pref at the end, with when it was first kept (the
  // expiry counts from the import).
  void KeepForLater(ImportedExtension extension) {
    if (extension.pending_since.is_null()) {
      extension.pending_since = base::Time::Now();
    }
    result_.pending.push_back(extension.name);
    still_pending_.push_back(std::move(extension));
  }

  // extensions::ExtensionRegistryObserver:
  void OnExtensionLoaded(content::BrowserContext* browser_context,
                         const Extension* extension) override {
    // Koan's own uBO, waited for: its settings now.
    if (ublock_wait_.IsRunning() && extension->id() == kUBlockOriginId) {
      ublock_wait_.Stop();
      RestoreUBlock();
      return;
    }
    if (reloading_.erase(extension->id()) && reloading_.empty() &&
        reload_timeout_.IsRunning()) {
      reload_timeout_.Stop();
      Finish();
    }
  }
  void OnShutdown(ExtensionRegistry* registry) override {
    registry_observation_.Reset();
  }

  // The pins, in the source's order after the user's own; what is still to
  // come, kept for the next start in place of what this run tried. Once the
  // extensions reloaded for their Incognito or file access are back (or
  // after a while), so they are on when the import says it is done.
  void Finish() {
    Profile* profile = profile_.get();
    if (!profile) {
      delete this;
      return;
    }
    if (!reloading_.empty() && registry_observation_.IsObserving() &&
        !reload_waited_) {
      reload_waited_ = true;
      reload_timeout_.Start(FROM_HERE, kReloadTimeout,
                            base::BindOnce(&ExtensionImporter::Finish,
                                           weak_factory_.GetWeakPtr()));
      return;
    }
    reload_timeout_.Stop();
    extensions::ExtensionPrefs* extension_prefs =
        extensions::ExtensionPrefs::Get(profile);
    extensions::ExtensionIdList pinned = extension_prefs->GetPinnedExtensions();
    const size_t pinned_before = pinned.size();
    for (std::string& id : pins_) {
      if (!std::ranges::contains(pinned, id)) {
        pinned.push_back(std::move(id));
      }
    }
    if (pinned.size() != pinned_before) {
      // ToolbarActionsModel follows the pref (and so Koan's URL bar buttons).
      extension_prefs->SetPinnedExtensions(pinned);
    }
    {
      ScopedListPrefUpdate pending(profile->GetPrefs(),
                                   prefs::kImportPendingExtensions);
      pending->EraseIf([&](const base::Value& entry) {
        const std::string* id =
            entry.is_dict() ? entry.GetDict().FindString("id") : nullptr;
        return !id || handled_.contains(*id);
      });
      for (const ImportedExtension& extension : still_pending_) {
        pending->Append(PendingExtensionToDict(extension));
      }
    }
    VLOG(1) << "Koan import: " << result_.brought_ids.size() << " extensions, "
            << result_.pending.size() << " pending, "
            << result_.not_brought.size() << " not brought";
    std::move(done_).Run(std::move(result_));
    delete this;
  }

  const base::WeakPtr<Profile> profile_;
  std::vector<ImportedExtension> queue_;
  size_t next_ = 0;
  std::optional<ImportedExtension> ublock_;
  bool ublock_enabled_ = false;
  const std::string browser_name_;
  ExtensionImportDone done_;
  // The ids this run tried (their pending entries are replaced).
  std::set<std::string> handled_;
  std::vector<ImportedExtension> still_pending_;
  std::vector<std::string> pins_;
  ExtensionImportResult result_;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  scoped_refptr<extensions::CrxInstaller> installer_;
  // Reloaded and not loaded again yet.
  std::set<std::string> reloading_;
  bool reload_waited_ = false;
  base::OneShotTimer reload_timeout_;
  // Waited for Koan's own uBO to be installed (once).
  bool ublock_waited_ = false;
  base::OneShotTimer ublock_wait_;
  base::ScopedObservation<ExtensionRegistry,
                          extensions::ExtensionRegistryObserver>
      registry_observation_{this};
  base::WeakPtrFactory<ExtensionImporter> weak_factory_{this};
};

void StartImporter(base::WeakPtr<Profile> profile,
                   ImportedExtensions extensions,
                   std::string browser_name,
                   ExtensionImportDone done) {
  if (!profile) {
    return;
  }
  (new ExtensionImporter(profile.get(), std::move(extensions),
                         std::move(browser_name), std::move(done)))
      ->Start();
}

}  // namespace

ExtensionImportResult::ExtensionImportResult() = default;
ExtensionImportResult::ExtensionImportResult(ExtensionImportResult&&) = default;
ExtensionImportResult& ExtensionImportResult::operator=(
    ExtensionImportResult&&) = default;
ExtensionImportResult::~ExtensionImportResult() = default;

void WriteExtensions(Profile* profile,
                     ImportedExtensions extensions,
                     const std::string& browser_name,
                     ExtensionImportDone done) {
  if (!profile || profile->IsOffTheRecord()) {
    ExtensionImportResult result;
    result.not_in_store = std::move(extensions.not_brought);
    std::move(done).Run(std::move(result));
    return;
  }
  // The extension system has long been ready by the time an import runs;
  // Post() runs at once then.
  extensions::ExtensionSystem::Get(profile)->ready().Post(
      FROM_HERE,
      base::BindOnce(&StartImporter, profile->GetWeakPtr(),
                     std::move(extensions), browser_name, std::move(done)));
}

void ResumeExtensionImport(Profile* profile, ExtensionImportDone done) {
  if (!profile || profile->IsOffTheRecord() ||
      profile->GetUserData(kResumedKey)) {
    return;
  }
  profile->SetUserData(kResumedKey, std::make_unique<ResumedMarker>());
  ImportedExtensions extensions;
  std::set<std::string> expired_ids;
  for (const base::Value& entry :
       profile->GetPrefs()->GetList(prefs::kImportPendingExtensions)) {
    if (!entry.is_dict()) {
      continue;
    }
    std::optional<ImportedExtension> extension =
        PendingExtensionFromDict(entry.GetDict());
    if (!extension) {
      continue;
    }
    if (IsPendingExpired(*extension, base::Time::Now())) {
      expired_ids.insert(extension->id);
      extensions.expired.push_back(extension->name);
      continue;
    }
    if (IsUBlock(extension->id)) {
      extensions.ublock = std::move(*extension);
    } else {
      extensions.store.push_back(std::move(*extension));
    }
  }
  if (!expired_ids.empty()) {
    // Never tried again: a store install or a uBO restore that long after
    // the import would surprise the user.
    ScopedListPrefUpdate pending(profile->GetPrefs(),
                                 prefs::kImportPendingExtensions);
    pending->EraseIf([&](const base::Value& entry) {
      const std::string* id =
          entry.is_dict() ? entry.GetDict().FindString("id") : nullptr;
      return id && expired_ids.contains(*id);
    });
  }
  if (extensions.store.empty() && !extensions.ublock &&
      extensions.expired.empty()) {
    return;
  }
  WriteExtensions(profile, std::move(extensions), std::string(),
                  std::move(done));
}

}  // namespace koan::importer
