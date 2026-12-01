// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_SAD_TAB_TIP_H_
#define KOAN_BROWSER_KOAN_SAD_TAB_TIP_H_

#include <optional>
#include <string>
#include <string_view>

#include "base/values.h"
#include "ui/base/accelerators/accelerator.h"

// The crashed-tab page's private-window tip, in Koan's words and with Koan's
// key: Zen moved "new private window" to Shift+Accel+P, and Chromium's
// Shift+Accel+N, which the page names, is Zen's New Blank Window. Pure logic
// for koan_sad_tab.h; tested in koan_sad_tab_tip_unittest.cc.
namespace koan {

// The key Koan runs "new private window" on (shortcuts::Action::
// kNewPrivateWindow), with the user's own keys from `shortcut_overrides`
// (prefs::kShortcuts); none if the user cleared it.
std::optional<ui::Accelerator> PrivateWindowKey(
    const base::DictValue& shortcut_overrides);

// The tip "Open page in a new private window (⇧⌘P)": "private window" on
// macOS, as Koan's File menu says, "Incognito window" elsewhere, as
// Chromium's app menu on Linux says. `key_text` is the key's menu text
// (ui::Accelerator::GetShortcutText()); empty leaves out the brackets.
std::u16string PrivateWindowTip(std::u16string_view key_text, bool macos);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SAD_TAB_TIP_H_
