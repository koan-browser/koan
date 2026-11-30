// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_SAFETY_H_
#define KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_SAFETY_H_

namespace extensions {
class Extension;
}  // namespace extensions

namespace koan::ublock {

// Whether Safety Hub skips its off-store warning ("Review one extension that
// may be unsafe … can't verify where this extension comes from") for
// `extension`. Called from SafetyCheckShouldShowOffstoreExtension()
// (chrome/browser/extensions/extension_safety_check_utils.cc, #643). Only for
// what Koan vouches for:
// - Koan's built-in uBlock Origin (kUBlockOriginId), installed, not loaded
//   unpacked: no CRX can carry its ID, since Koan never kept its private key,
//   but an unpacked manifest can copy its public key;
// - a Manifest V2 extension installed from the Chrome Web Store, which no
//   longer serves any (it now says it doesn't know them), while Koan keeps
//   MV2 working.
// Everything else keeps the warning: unpacked extensions with developer mode
// off, MV3 extensions, and MV2 ones that didn't come from the store. The
// malware, policy and unwanted-software warnings come first and are never
// skipped.
bool SkipsOffStoreWarning(const extensions::Extension& extension);

}  // namespace koan::ublock

#endif  // KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_SAFETY_H_
