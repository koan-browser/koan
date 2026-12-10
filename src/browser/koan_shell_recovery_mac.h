// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_SHELL_RECOVERY_MAC_H_
#define KOAN_BROWSER_KOAN_SHELL_RECOVERY_MAC_H_

#include "ui/gfx/native_ui_types.h"

namespace koan {

// A Webium tab drag on the Mac holds the mouse with a
// remote_cocoa::CocoaMouseCapture on the dragged window
// (tabs_api::MacInputAdapter). If the mouse is captured on `window`, takes
// the capture and lets it go, which tells the drag it lost capture: its
// session ends as cancelled, as on Aura when the window loses capture.
void ReleaseTabDragCaptureMac(gfx::NativeWindow window);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SHELL_RECOVERY_MAC_H_
