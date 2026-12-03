// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_window_frame_sync_mac.h"

#include "ui/accelerated_widget_mac/ca_transaction_observer.h"

namespace koan {

void ShowNextWindowResizeWithItsFrame() {
  // Each window's bridge is a pre-commit observer: it holds the commit while
  // its content's size differs from its last compositor frame's
  // (NativeWidgetNSWindowBridge::ShouldWaitInPreCommit()), pumping the
  // compositor's tasks until the frame arrives.
  ui::CATransactionCoordinator::Get().Synchronize();
}

}  // namespace koan
