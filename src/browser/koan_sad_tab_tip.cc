// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/koan_sad_tab_tip.h"

#include "koan/browser/koan_shortcut_table.h"

namespace koan {
std::optional<ui::Accelerator> PrivateWindowKey(
    const base::DictValue& shortcut_overrides) {
  for (const shortcuts::Binding& binding :
       shortcuts::Bindings(shortcut_overrides)) {
    if (binding.action == shortcuts::Action::kNewPrivateWindow) {
      return binding.accelerator;
    }
  }
  return std::nullopt;
}

std::u16string PrivateWindowTip(std::u16string_view key_text, bool macos) {
  std::u16string tip = macos ? u"Open page in a new private window"
                             : u"Open page in a new Incognito window";
  if (!key_text.empty()) {
    tip.append(u" (").append(key_text).append(u")");
  }
  return tip;
}

}  // namespace koan
