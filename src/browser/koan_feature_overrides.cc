// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_feature_overrides.h"

#include "chrome/common/chrome_features.h"
#include "components/surface_embed/common/features.h"
#include "components/variations/feature_overrides.h"
#include "extensions/common/extension_features.h"

namespace koan {

void RegisterFeatureOverrides(variations::FeatureOverrides& overrides) {
  // Koan's shell is Chromium's WebUI browser window ("Webium"): the whole
  // window's chrome is one WebUI document, with tab contents embedded through
  // SurfaceEmbed. Same set as chrome://flags/#webium.
  overrides.EnableFeature(features::kWebium);
  overrides.EnableFeature(surface_embed::features::kSurfaceEmbed);
  overrides.EnableFeature(extensions_features::kExtensionsMenuAccessControl);
}

}  // namespace koan
