// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_MENU_KEYS_H_
#define KOAN_BROWSER_KOAN_MENU_KEYS_H_

#include <map>

#include "ui/base/accelerators/accelerator.h"

namespace koan {

// The macOS menu bar's keys, by command id (Chrome's AcceleratorsCocoa
// table, which the menu items and the menus' key labels read): Koan's keys
// (koan_accelerators.h) replace Chrome's by the same rule as Accelerators(),
// so a command Koan moved shows Koan's key (Cmd+S on compact mode, Cmd+Opt+
// Shift+S on Save Page, Cmd+Shift+D on Pin Tab) and a Chrome item on a key
// Koan took shows none (Bookmark All Tabs). The menu bar also runs these keys,
// so a moved command's old key (Cmd+Shift+L) does nothing any more.
// This header is what AcceleratorsCocoa includes; the definition is in
// koan_accelerators.cc and links through //koan/browser:accelerators.
void ApplyKoanMenuKeys(std::map<int, ui::Accelerator>& menu_keys);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_MENU_KEYS_H_
