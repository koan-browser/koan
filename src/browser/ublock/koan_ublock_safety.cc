// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ublock/koan_ublock_safety.h"

#include "extensions/common/extension.h"
#include "extensions/common/manifest.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/ublock/koan_ublock_ids.h"

namespace koan::ublock {

bool SkipsOffStoreWarning(const extensions::Extension& extension) {
  if (extensions::Manifest::IsUnpackedLocation(extension.location())) {
    return false;
  }
  if (extension.id() == kUBlockOriginId) {
    return true;
  }
  return extension.manifest_version() < 3 && extension.from_webstore() &&
         features::AreManifestV2ExtensionsAllowed();
}

}  // namespace koan::ublock
