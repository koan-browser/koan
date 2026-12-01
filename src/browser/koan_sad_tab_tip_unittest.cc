// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/koan_sad_tab_tip.h"

#include "base/values.h"
#include "koan/browser/koan_shortcut_table.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"

namespace koan {

namespace {

// Zen's private window key, Shift+Accel+P (Cmd on macOS, Ctrl elsewhere).
const ui::Accelerator kZenKey(ui::VKEY_P,
                              ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN);

}  // namespace

// Issue #677: the crashed-tab page named Chromium's Shift+Accel+N, which is
// Zen's New Blank Window in Koan.
TEST(KoanSadTabTipTest, KeyIsZensPrivateWindowKey) {
  EXPECT_EQ(PrivateWindowKey(base::DictValue()), kZenKey);
  EXPECT_NE(PrivateWindowKey(base::DictValue()),
            ui::Accelerator(ui::VKEY_N,
                            ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN));
}

TEST(KoanSadTabTipTest, KeyFollowsTheUsersShortcut) {
  const ui::Accelerator custom(ui::VKEY_I,
                               ui::EF_PLATFORM_ACCELERATOR | ui::EF_ALT_DOWN);
  base::DictValue rebound;
  rebound.Set("private-browsing", shortcuts::ToPrefValue(custom));
  EXPECT_EQ(PrivateWindowKey(rebound), custom);

  base::DictValue cleared;
  cleared.Set("private-browsing", shortcuts::ToPrefValue(ui::Accelerator()));
  EXPECT_EQ(PrivateWindowKey(cleared), std::nullopt);
}

TEST(KoanSadTabTipTest, Text) {
  EXPECT_EQ(PrivateWindowTip(u"⇧⌘P", /*macos=*/true),
            u"Open page in a new private window (⇧⌘P)");
  EXPECT_EQ(PrivateWindowTip(u"Ctrl+Shift+P", /*macos=*/false),
            u"Open page in a new Incognito window (Ctrl+Shift+P)");
  // No key: no brackets.
  EXPECT_EQ(PrivateWindowTip(u"", /*macos=*/false),
            u"Open page in a new Incognito window");
}

}  // namespace koan
