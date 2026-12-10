// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ublock/koan_ublock_logic.h"

#include "koan/browser/ublock/koan_ublock_ids.h"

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

StartupHold::Step StartupHold::OnExtensionsReady(bool has_enabled_ublock) {
  if (has_enabled_ublock || state_ == State::kDone) {
    return Step::kNone;
  }
  const bool was_held = state_ == State::kHeld;
  state_ = State::kDone;
  return was_held ? Step::kReleaseNoUBlock : Step::kStopWatching;
}

StartupHold::Step StartupHold::OnReadyListener() {
  if (state_ == State::kDone) {
    return Step::kNone;
  }
  const bool was_held = state_ == State::kHeld;
  state_ = State::kDone;
  return was_held ? Step::kReleaseReady : Step::kLateReady;
}

StartupHold::Step StartupHold::OnTimeLimit() {
  if (state_ != State::kHeld) {
    return Step::kNone;
  }
  state_ = State::kLate;
  return Step::kReleaseTimeLimit;
}

bool IsReadyListener(std::string_view extension_id,
                     bool is_lazy,
                     bool same_profile) {
  return !is_lazy && same_profile && extension_id == kUBlockOriginId;
}

}  // namespace koan::ublock
