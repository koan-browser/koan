// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_LOGIC_H_
#define KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_LOGIC_H_

#include <optional>
#include <string_view>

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

// The start-up hold's decisions in one profile, without the browser
// (koan_ublock_startup_hold.cc has the why). From the moment the profile is
// added its http and https page loads wait until its uBlock Origin is ready,
// there turns out to be no enabled uBlock Origin, or the time limit passes.
// After the limit the hold keeps watching, only to log once when uBlock
// Origin did become ready, so a slow start can be told from one that never
// got ready. Page loads it let go are never held again.
class StartupHold {
 public:
  enum class State {
    // Page loads wait.
    kHeld,
    // The limit passed and page loads went on unfiltered; still watching.
    kLate,
    // Nothing more to do or watch.
    kDone,
  };

  // What the caller does after an event.
  enum class Step {
    kNone,
    // Let the held page loads go: uBlock Origin can filter them.
    kReleaseReady,
    // Let them go: the profile has no enabled uBlock Origin.
    kReleaseNoUBlock,
    // Let them go unfiltered: the limit passed. Keep watching.
    kReleaseTimeLimit,
    // uBlock Origin became ready after the limit: log it, stop watching.
    kLateReady,
    // Stop watching after the limit: no enabled uBlock Origin will get ready.
    kStopWatching,
  };

  State state() const { return state_; }
  // Whether a new page load of the profile waits.
  bool holds() const { return state_ == State::kHeld; }
  // Whether uBlock Origin's listeners are still watched for.
  bool watches() const { return state_ != State::kDone; }

  // The profile's extensions are loaded; `has_enabled_ublock`: Koan's uBlock
  // Origin is installed and on in it.
  Step OnExtensionsReady(bool has_enabled_ublock);
  // uBlock Origin registered the listener IsReadyListener() picks.
  Step OnReadyListener();
  // The time limit passed.
  Step OnTimeLimit();

 private:
  State state_ = State::kHeld;
};

// The event whose listener tells that uBlock Origin can filter: the pinned
// release adds it only in webRequest.start(), after its filters are loaded
// (js/start.js, js/traffic.js; scripts/tests/test_ublock_bundle.py checks it).
inline constexpr char kStartupHoldReadyEvent[] = "webRequest.onResponseStarted";

// Whether a listener of kStartupHoldReadyEvent means the profile's uBlock
// Origin is ready: Koan's uBlock Origin's own (`extension_id`), from its
// running page (not `is_lazy`, a registration kept from an earlier run), in
// the held profile (`same_profile`).
bool IsReadyListener(std::string_view extension_id,
                     bool is_lazy,
                     bool same_profile);

}  // namespace koan::ublock

#endif  // KOAN_BROWSER_UBLOCK_KOAN_UBLOCK_LOGIC_H_
