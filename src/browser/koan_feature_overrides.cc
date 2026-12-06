// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_feature_overrides.h"

#include "chrome/common/chrome_features.h"
#include "components/network_time/network_time_tracker.h"
#include "components/omnibox/browser/aim_eligibility_service_features.h"
#include "components/omnibox/common/omnibox_features.h"
#include "components/optimization_guide/core/optimization_guide_features.h"
#include "components/permissions/features.h"
#include "components/search/ntp_features.h"
#include "components/surface_embed/common/features.h"
#include "components/sync/base/features.h"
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
  // The URL bar's searchbox handler runs autocomplete itself instead of
  // through an OmniboxEditModel, whose SetUserText ran a second, synchronous
  // autocomplete (AutocompleteClassifier) on every key, so history matching
  // ran twice. koan_searchbox_handler.cc gives that controller Koan's config.
  // Checked against keyword mode, opening with modifiers and switch-to-tab:
  // .agents/notes/features/url-bar.md
  overrides.EnableFeature(omnibox::kWebUISearchboxWithoutModelController);

  // No requests to Google the user didn't cause. Measured on a fresh profile:
  // .agents/notes/findings/base-network-traffic-2026-12-06.md
  //
  // Clock check against clients2.google.com/time every few minutes (only
  // sharpens the "your clock is wrong" interstitial).
  overrides.DisableFeature(network_time::kNetworkTimeServiceQuerying);
  // Google's AI Mode in the omnibox. Its eligibility check
  // (www.google.com/async/folae) runs at start and again whenever Google
  // cookies change; turning off only the startup request still left the
  // second. The shell shows no AI Mode entry.
  overrides.DisableFeature(omnibox::kAimEnabled);
  // The new tab page's Google bar: a remote Google script that logs to
  // play.google.com. (kNtpLogo only hides the logo; the doodle is fetched
  // anyway.)
  overrides.DisableFeature(ntp_features::kNtpOneGoogleBar);
  // Chrome's later sign-in promos, among them chrome://history's "Sync
  // history" card, which shows whenever no account syncs history and doesn't
  // check that signing in is possible. Koan can't sign in to Google
  // (disable-gaia), so every one of them is a dead end. Agent decision, owner
  // to review: .agents/notes/features/library.md.
  overrides.DisableFeature(syncer::kUnoPhase2FollowUp);

  // Components Koan doesn't download at first start (the rest, which no
  // feature gates, are in koan_component_filter.cc). Owner's decision:
  // .agents/notes/decisions/2026-12-06-owner-answers-shell-base.md
  //
  // Optimization Guide: its hints component, and with it the whole
  // optimization guide service (Google's page hints and the on-device AI
  // features built on it; their models come through the manifest Koan cuts).
  overrides.DisableFeature(optimization_guide::features::kOptimizationHints);
  // Permission prediction models (the geolocation one is downloaded as a
  // component; notifications would be next). They only quiet prompts.
  overrides.DisableFeature(
      permissions::features::kPermissionOnDeviceGeolocationPredictions);
  overrides.DisableFeature(
      permissions::features::kPermissionOnDeviceNotificationPredictions);
  // On-device head suggest: its model component is registered unless both
  // are off, and the provider only runs with Google as the search engine.
  overrides.DisableFeature(omnibox::kOnDeviceHeadProviderIncognito);
  overrides.DisableFeature(omnibox::kOnDeviceHeadProviderNonIncognito);
}

}  // namespace koan
