// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_FEATURE_OVERRIDES_H_
#define KOAN_BROWSER_KOAN_FEATURE_OVERRIDES_H_

namespace variations {
class FeatureOverrides;
}

namespace koan {

// Koan's feature defaults, applied where Chromium applies its own
// (ChromeBrowserFieldTrials::RegisterFeatureOverrides). A command-line
// --enable-features / --disable-features still wins.
void RegisterFeatureOverrides(variations::FeatureOverrides& overrides);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_FEATURE_OVERRIDES_H_
