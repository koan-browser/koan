// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_INSTALLER_H_
#define KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_INSTALLER_H_

#include "base/files/file_path.h"

namespace content {
class BrowserContext;
}  // namespace content

namespace koan::ublock {

// uBlock Origin is built into Koan, on for everyone, as in Helium (#643).
// Koan ships the unmodified upstream release zip as a separate file
// (//koan/third_party/ublock, koan_ublock/ next to the browser) and installs
// it into each profile as an ordinary extension, with Koan's own ID
// (koan_ublock_ids.h): it shows in the toolbar and the extensions menu, the
// user can pin it, open its dashboard, turn it off or remove it, and Koan
// keeps that choice. A Koan release with a newer zip updates the profile's
// copy (koan_ublock_logic.h has the rules).
//
// Called by ExtensionService::Init() (the patch to extension_service.cc) for
// every profile with extensions, Space profiles and imported profiles
// included, once the profile's installed extensions are loaded and before its
// first window opens. The install itself runs on the extension file thread
// and takes about a second. Does nothing with --disable-default-apps (set in
// browser tests), with extensions off, or with kKoanBuiltInUBlockOrigin off.
void OnInstalledExtensionsLoaded(content::BrowserContext* context);

// koan_ublock/ in the app (Koan.app/Contents/Resources on macOS, next to the
// binary elsewhere).
base::FilePath BundleDir();

}  // namespace koan::ublock

#endif  // KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_INSTALLER_H_
