// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ublock/koan_ublock_installer.h"

#include <optional>

#include "base/command_line.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/path_service.h"
#include "base/version.h"
#include "build/build_config.h"
#include "chrome/common/chrome_switches.h"
#include "components/prefs/pref_service.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/browser_context.h"
#include "extensions/browser/crx_installer.h"
#include "extensions/browser/extension_file_task_runner.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extensions_browser_client.h"
#include "extensions/common/constants.h"
#include "extensions/common/extension.h"
#include "extensions/common/file_util.h"
#include "extensions/common/mojom/manifest.mojom-shared.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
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

void OnInstalled(base::WeakPtr<content::BrowserContext> context,
                 const base::FilePath& unzipped,
                 const std::optional<extensions::CrxInstallError>& error) {
  DeleteSoon(unzipped);
  if (error) {
    // Not marked as installed: the next start tries again.
    LOG(ERROR) << "uBlock Origin: install failed: " << error->message();
    return;
  }
  if (context) {
    user_prefs::UserPrefs::Get(context.get())
        ->SetBoolean(prefs::kUBlockOriginInstalled, true);
  }
}

void Install(base::WeakPtr<content::BrowserContext> context,
             BundledAction action,
             Unzipped unzipped) {
  // The profile may have closed while the zip was unpacking.
  if (unzipped.root.empty() || !context) {
    if (!unzipped.dir.empty()) {
      DeleteSoon(unzipped.dir);
    }
    return;
  }

  scoped_refptr<extensions::CrxInstaller> installer =
      extensions::CrxInstaller::CreateSilent(context.get());
  // An ordinary install, as from the store. Its manifest has no update URL,
  // so the extension updater asks the Web Store, which has nothing under
  // Koan's ID (no one has its private key): Koan releases update it.
  installer->set_install_source(extensions::mojom::ManifestLocation::kInternal);
  installer->set_expected_id(kUBlockOriginId);
  installer->set_expected_version(base::Version(kBundledVersion),
                                  /*fail_install_if_unexpected=*/true);
  // Granted its permissions with no prompt, a newer release's too (otherwise
  // the extension would load off, "needs new permissions").
  installer->set_allow_silent_install(true);
  installer->set_install_immediately(true);
  // Koan's own ID means nothing to Chrome sync: never synced, so a removal
  // on another device doesn't remove it here.
  installer->set_do_not_sync(true);
  installer->set_delete_source(true);
  installer->AddInstallerCallback(
      base::BindOnce(&OnInstalled, context, unzipped.dir));
  if (action == BundledAction::kUpdate) {
    // Keeps the installed copy's location, settings, data and state.
    installer->UpdateExtensionFromUnpackedCrx(
        kUBlockOriginId, kUBlockOriginPublicKey, unzipped.root);
  } else {
    installer->InstallUnpackedCrx(kUBlockOriginId, kUBlockOriginPublicKey,
                                  unzipped.root);
  }
}

}  // namespace

base::FilePath BundleDir() {
#if BUILDFLAG(IS_MAC)
  // In the app, through //koan/third_party/ublock:ublock_bundle_data. Tests
  // run unbundled and read the build dir's copy, as on Linux.
  if (base::apple::AmIBundled()) {
    return base::apple::OuterBundlePath()
        .Append("Contents")
        .Append("Resources")
        .Append("koan_ublock");
  }
#endif
  base::FilePath dir;
  base::PathService::Get(base::DIR_MODULE, &dir);
  return dir.Append(FILE_PATH_LITERAL("koan_ublock"));
}

void OnInstalledExtensionsLoaded(content::BrowserContext* context) {
  if (!features::IsBuiltInUBlockOriginEnabled() ||
      base::CommandLine::ForCurrentProcess()->HasSwitch(
          switches::kDisableDefaultApps)) {
    return;
  }
  // Not where the user can't have extensions (Guest, the system profile).
  // Agent profiles have no extension system, so they never get here.
  auto* registrar = extensions::ExtensionRegistrar::Get(context);
  if (!registrar || !registrar->extensions_enabled() ||
      !extensions::ExtensionsBrowserClient::Get()->CanUseNonComponentExtensions(
          context)) {
    return;
  }

  PrefService* prefs = user_prefs::UserPrefs::Get(context);
  std::optional<base::Version> installed;
  if (const extensions::Extension* extension =
          extensions::ExtensionRegistry::Get(context)->GetInstalledExtension(
              kUBlockOriginId)) {
    installed = extension->version();
    // Remembered from now on, wherever it came from (Koan, an import): if
    // the user removes it, it stays removed.
    prefs->SetBoolean(prefs::kUBlockOriginInstalled, true);
  }
  const BundledAction action =
      DecideBundledAction(prefs->GetBoolean(prefs::kUBlockOriginInstalled),
                          installed, base::Version(kBundledVersion));
  if (action == BundledAction::kNone) {
    return;
  }

  extensions::GetExtensionFileTaskRunner()->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&UnzipBundle, BundleDir().AppendASCII(kBundledZip),
                     registrar->install_directory()),
      base::BindOnce(&Install, context->GetWeakPtr(), action));
}

}  // namespace koan::ublock
