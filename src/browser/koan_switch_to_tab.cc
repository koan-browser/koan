// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/koan_switch_to_tab.h"

namespace koan {

bool CanSwitchToTab(std::string_view window_profile,
                    const SwitchToTabCandidate& tab) {
  if (tab.agent) {
    return false;
  }
  return !tab.container_page || tab.profile == window_profile;
}

}  // namespace koan
