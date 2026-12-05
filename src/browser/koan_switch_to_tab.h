// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_SWITCH_TO_TAB_H_
#define KOAN_BROWSER_KOAN_SWITCH_TO_TAB_H_

#include <string>
#include <string_view>

namespace koan {

// An open tab, as Switch to Tab sees it (#743).
struct SwitchToTabCandidate {
  // An agent's own tab, or a user's tab an agent leases.
  bool agent = false;
  // A page a profile (a Space's container) can hold: a web page, about:,
  // data:, file:, the new tab page. Not chrome://settings and the like,
  // extension pages or DevTools, which are in no container.
  bool container_page = true;
  // The container the tab is in, Serialize()d (koan_container_partition.h);
  // empty for the default partition, Koan's Default profile.
  std::string profile;
};

// Whether the URL bar of a window whose profile is `window_profile` (its
// active Space's container, Serialize()d; empty for Default) may offer
// `tab` as an open tab and switch to it: Switch to Tab never lands on
// another profile's tab (other cookies, other logins) nor on an agent's.
// A page that is in no container (chrome://settings) is everyone's, as
// upstream has it.
bool CanSwitchToTab(std::string_view window_profile,
                    const SwitchToTabCandidate& tab);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SWITCH_TO_TAB_H_
