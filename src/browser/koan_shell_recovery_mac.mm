// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_shell_recovery_mac.h"

#import <Cocoa/Cocoa.h>

#include "components/remote_cocoa/app_shim/mouse_capture.h"
#include "components/remote_cocoa/app_shim/mouse_capture_delegate.h"

namespace koan {

namespace {

// A capture that swallows nothing; it exists only to take the capture away.
class StealCaptureDelegate : public remote_cocoa::CocoaMouseCaptureDelegate {
 public:
  explicit StealCaptureDelegate(NSWindow* window) : window_(window) {}

  // remote_cocoa::CocoaMouseCaptureDelegate:
  bool PostCapturedEvent(NSEvent* event) override { return false; }
  void OnMouseCaptureLost() override {}
  NSWindow* GetWindow() const override { return window_; }

 private:
  NSWindow* __weak window_;
};

}  // namespace

void ReleaseTabDragCaptureMac(gfx::NativeWindow window) {
  NSWindow* ns_window = window.GetNativeNSWindow();
  if (!ns_window ||
      remote_cocoa::CocoaMouseCapture::GetGlobalCaptureWindow() != ns_window) {
    return;
  }
  // A new CocoaMouseCapture deactivates the one before it, whose delegate
  // hears OnMouseCaptureLost(): MacInputAdapter reports kCaptureChanged and
  // the drag session is cancelled. Ours ends at once, so nothing is held.
  StealCaptureDelegate delegate(ns_window);
  remote_cocoa::CocoaMouseCapture capture(&delegate);
}

}  // namespace koan
