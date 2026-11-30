// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ublock/koan_ublock_logic.h"

namespace koan::ublock {

BundledAction DecideBundledAction(bool installed_before,
                                  const std::optional<base::Version>& installed,
                                  const base::Version& bundled) {
  if (!bundled.IsValid()) {
    return BundledAction::kNone;
  }
  if (installed) {
    return !installed->IsValid() || *installed < bundled
               ? BundledAction::kUpdate
               : BundledAction::kNone;
  }
  // Not in the profile: never installed (a new profile, or one from before
  // Koan built uBlock Origin in), or the user removed it.
  return installed_before ? BundledAction::kNone : BundledAction::kInstall;
}

}  // namespace koan::ublock
