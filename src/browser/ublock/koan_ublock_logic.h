// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_LOGIC_H_
#define KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_LOGIC_H_

#include <optional>

#include "base/version.h"

namespace koan::ublock {

// What Koan does with the uBlock Origin it ships, in one profile, at start.
enum class BundledAction {
  kNone,
  // A first install: the profile never had it.
  kInstall,
  // A newer release than the profile's: install it over the old one, which
  // keeps its settings, its data and whether it is on.
  kUpdate,
};

// `installed_before`: Koan installed or found the built-in uBlock Origin in
// this profile before (prefs::kUBlockOriginInstalled). `installed`: its
// version, if the profile has it now (on or off). `bundled`: the version Koan
// ships.
// Koan installs it once per profile and never again once the user removed it;
// it only ever updates the profile's copy to a newer release, never touches
// whether it is on, and never downgrades it.
BundledAction DecideBundledAction(bool installed_before,
                                  const std::optional<base::Version>& installed,
                                  const base::Version& bundled);

}  // namespace koan::ublock

#endif  // KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_LOGIC_H_
