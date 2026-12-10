// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_FEATURES_H_
#define KOAN_BROWSER_KOAN_FEATURES_H_

#include "base/feature_list.h"

// Koan's own features: kill switches for Koan behaviour that a build may have
// to turn off without a new release (--disable-features=<name without the
// k>). Names start with kKoan and are unique in the binary
// (.agents/notes/decisions/2026-10-19-feature-names-kkoan-prefixed.md).
// Upstream features Koan changes the default of are in
// koan_feature_overrides.cc instead.
namespace koan::features {

// Start-up page loads wait until the profile's uBlock Origin can filter them
// (koan_ublock_startup_hold.cc, #839). On. Off: no hold, pages restored at
// start-up load before uBlock Origin is ready, as in Chromium. Every test
// but the uBlock Origin ones runs with it off (scripts/koan_test_env.sh).
BASE_DECLARE_FEATURE(kKoanUBlockStartupHold);

}  // namespace koan::features

#endif  // KOAN_BROWSER_KOAN_FEATURES_H_
