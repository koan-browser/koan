// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ublock/koan_ublock.h"

#include <optional>

#include "base/command_line.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/one_shot_event.h"
#include "base/path_service.h"
#include "base/scoped_observation.h"
#include "base/version.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/extensions/api/developer_private/developer_private_api.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_manager_observer.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/common/extensions/api/developer_private.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "extensions/browser/crx_installer.h"
#include "extensions/browser/extension_file_task_runner.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_system.h"
#include "extensions/browser/extensions_browser_client.h"
#include "extensions/common/constants.h"
#include "extensions/common/extension.h"
#include "extensions/common/file_util.h"
#include "extensions/common/mojom/manifest.mojom-shared.h"
#include "koan/browser/ublock/koan_ublock_ids.h"
#include "koan/browser/ublock/koan_ublock_logic.h"
#include "third_party/zlib/google/zip.h"

#if BUILDFLAG(IS_MAC)
#include "base/apple/bundle_locations.h"
#include "base/apple/foundation_util.h"
#endif

namespace koan::ublock {

namespace {

// From //koan/third_party/ublock/ublock.gni.
constexpr char kBundledVersion[] = KOAN_UBLOCK_VERSION;
constexpr char kBundledZip[] = KOAN_UBLOCK_ZIP;

// Set once Koan installed uBlock Origin in the profile or found it there, so
// a removal is never undone. The old build's name, so its profiles keep their
// state.
constexpr char kInstalledPref[] = "koan.ublock_origin.installed";

// koan_ublock/ in the app: the framework's Resources on macOS
// (//koan/third_party/ublock:ublock_bundle_data), next to the binary
// elsewhere (:ublock_files, /app/koan/koan_ublock in the Flatpak).
base::FilePath BundleDir() {
#if BUILDFLAG(IS_MAC)
  if (base::apple::AmIBundled()) {
    return base::apple::FrameworkBundlePath()
        .Append("Resources")
        .Append("koan_ublock");
  }
#endif
  base::FilePath dir;
  base::PathService::Get(base::DIR_MODULE, &dir);
  return dir.Append(FILE_PATH_LITERAL("koan_ublock"));
}

// The bundled release, unzipped for an install.
struct Unzipped {
  // A new folder in the profile's extension temp dir, on the same disk as
  // the profile's extensions, so the install moves the extension into place.
  // Deleted after the install.
  base::FilePath dir;
  // The extension's root in it: the release zip holds one folder
  // (uBlock0.chromium/) with the manifest. Empty on failure.
  base::FilePath root;
};

// On the extension file thread.
Unzipped UnzipBundle(const base::FilePath& zip,
                     const base::FilePath& install_directory) {
  Unzipped result;
  const base::FilePath temp_root =
      extensions::file_util::GetInstallTempDir(install_directory);
  if (temp_root.empty() ||
      !base::CreateTemporaryDirInDir(
          temp_root, FILE_PATH_LITERAL("koan_ublock"), &result.dir)) {
    LOG(ERROR) << "uBlock Origin: no temp dir in " << install_directory;
    return {};
  }
  if (!zip::Unzip(zip, result.dir)) {
    LOG(ERROR) << "uBlock Origin: can't unzip " << zip;
    return result;
  }
  base::FileEnumerator folders(result.dir, /*recursive=*/false,
                               base::FileEnumerator::DIRECTORIES);
  for (base::FilePath folder = folders.Next(); !folder.empty();
       folder = folders.Next()) {
    if (base::PathExists(folder.Append(extensions::kManifestFilename))) {
      result.root = folder;
      break;
    }
  }
  if (result.root.empty()) {
    LOG(ERROR) << "uBlock Origin: no manifest in " << zip;
  }
  return result;
}

void DeleteSoon(const base::FilePath& dir) {
  extensions::GetExtensionFileTaskRunner()->PostTask(
      FROM_HERE,
      base::BindOnce(base::IgnoreResult(&base::DeletePathRecursively), dir));
}

// Safety Hub and chrome://extensions warn about an extension the Web Store
// doesn't list ("Koan can't verify where this extension comes from"), and
// Koan's ID is in no store. Koan vouches for this copy as the user would by
// choosing "Keep": upstream's own acknowledgement, at the off-store level
// only, so a malware or policy verdict still shows.
void AcknowledgeOffStoreWarning(Profile* profile) {
  namespace developer = extensions::api::developer_private;
  auto* extension_prefs = extensions::ExtensionPrefs::Get(profile);
  int acknowledged = 0;
  if (extension_prefs->ReadPrefAsInteger(
          kUBlockOriginId, extensions::kPrefAcknowledgeSafetyCheckWarningReason,
          &acknowledged) &&
      acknowledged !=
          static_cast<int>(developer::SafetyCheckWarningReason::kNone)) {
    return;
  }
  extension_prefs->SetIntegerPref(
      kUBlockOriginId, extensions::kPrefAcknowledgeSafetyCheckWarningReason,
      static_cast<int>(developer::SafetyCheckWarningReason::kOffstore));
}

void OnInstalled(base::WeakPtr<Profile> profile,
                 const base::FilePath& unzipped,
                 const std::optional<extensions::CrxInstallError>& error) {
  DeleteSoon(unzipped);
  if (error) {
    // Not marked as installed: the next start tries again.
    LOG(ERROR) << "uBlock Origin: install failed: " << error->message();
    return;
  }
  if (profile) {
    profile->GetPrefs()->SetBoolean(kInstalledPref, true);
    AcknowledgeOffStoreWarning(profile.get());
  }
}

void Install(base::WeakPtr<Profile> profile,
             BundledAction action,
             Unzipped unzipped) {
  // The profile may have closed while the zip was unpacking.
  if (unzipped.root.empty() || !profile) {
    if (!unzipped.dir.empty()) {
      DeleteSoon(unzipped.dir);
    }
    return;
  }

  scoped_refptr<extensions::CrxInstaller> installer =
      extensions::CrxInstaller::CreateSilent(profile.get());
  // A user's extension in every respect (not external: no sideload prompt,
  // no orphan removal; not from the store: no content verification).
  installer->set_install_source(extensions::mojom::ManifestLocation::kInternal);
  installer->set_expected_id(kUBlockOriginId);
  installer->set_expected_version(base::Version(kBundledVersion),
                                  /*fail_install_if_unexpected=*/true);
  // Granted its permissions with no prompt, a newer release's too (otherwise
  // the extension would load off, "needs new permissions").
  installer->set_allow_silent_install(true);
  installer->set_install_immediately(true);
  // Koan's ID means nothing to Chrome sync.
  installer->set_do_not_sync(true);
  installer->set_delete_source(true);
  installer->AddInstallerCallback(
      base::BindOnce(&OnInstalled, profile, unzipped.dir));
  if (action == BundledAction::kUpdate) {
    // Keeps the installed copy's settings, data and whether it is on.
    installer->UpdateExtensionFromUnpackedCrx(
        kUBlockOriginId, kUBlockOriginPublicKey, unzipped.root);
  } else {
    installer->InstallUnpackedCrx(kUBlockOriginId, kUBlockOriginPublicKey,
                                  unzipped.root);
  }
}

// Once the profile's installed extensions are loaded.
void OnExtensionsReady(base::WeakPtr<Profile> profile) {
  if (!profile) {
    return;
  }
  auto* registrar = extensions::ExtensionRegistrar::Get(profile.get());
  if (!registrar || !registrar->extensions_enabled() ||
      !extensions::ExtensionsBrowserClient::Get()->CanUseNonComponentExtensions(
          profile.get())) {
    return;
  }

  PrefService* prefs = profile->GetPrefs();
  std::optional<base::Version> installed;
  if (const extensions::Extension* extension =
          extensions::ExtensionRegistry::Get(profile.get())
              ->GetInstalledExtension(kUBlockOriginId)) {
    installed = extension->version();
    // Remembered from now on, wherever it came from: if the user removes it,
    // it stays removed.
    prefs->SetBoolean(kInstalledPref, true);
    AcknowledgeOffStoreWarning(profile.get());
  }
  const BundledAction action =
      DecideBundledAction(prefs->GetBoolean(kInstalledPref), installed,
                          base::Version(kBundledVersion));
  if (action == BundledAction::kNone) {
    return;
  }

  extensions::GetExtensionFileTaskRunner()->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&UnzipBundle, BundleDir().AppendASCII(kBundledZip),
                     registrar->install_directory()),
      base::BindOnce(&Install, profile, action));
}

class ProfileWatcher : public ProfileManagerObserver {
 public:
  void Start(ProfileManager* manager) {
    observation_.Observe(manager);
    for (Profile* profile : manager->GetLoadedProfiles()) {
      OnProfileAdded(profile);
    }
  }

  // ProfileManagerObserver:
  void OnProfileAdded(Profile* profile) override {
    // Guest and the profile picker's system profile have no extensions of
    // the user's; Incognito shares its parent's.
    if (!profile->IsRegularProfile() || profile->IsGuestSession() ||
        profile->IsSystemProfile()) {
      return;
    }
    extensions::ExtensionSystem* system =
        extensions::ExtensionSystem::Get(profile);
    if (!system) {
      return;
    }
    // Before session restore's first navigation (koan_ublock.h).
    HoldPageLoadsUntilReady(profile);
    system->ready().Post(
        FROM_HERE, base::BindOnce(&OnExtensionsReady, profile->GetWeakPtr()));
  }

  void OnProfileManagerDestroying() override { observation_.Reset(); }

 private:
  base::ScopedObservation<ProfileManager, ProfileManagerObserver> observation_{
      this};
};

}  // namespace

void Start() {
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          switches::kDisableDefaultApps)) {
    return;
  }
  ProfileManager* manager = g_browser_process->profile_manager();
  if (!manager) {
    return;
  }
  static base::NoDestructor<ProfileWatcher> watcher;
  watcher->Start(manager);
}

void RegisterProfilePrefs(PrefRegistrySimple* registry) {
  registry->RegisterBooleanPref(kInstalledPref, false);
}

}  // namespace koan::ublock
