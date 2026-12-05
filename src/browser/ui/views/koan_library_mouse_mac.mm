// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_library_mouse_mac.h"

#import <AppKit/AppKit.h>

#include "base/memory/weak_ptr.h"
#include "koan/browser/ui/views/koan_library_motion.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"

namespace koan {

namespace {

// The events after which the pointer may be somewhere else, or no button is
// held any more.
constexpr NSEventMask kEvents =
    NSEventMaskMouseMoved | NSEventMaskMouseEntered | NSEventMaskMouseExited |
    NSEventMaskLeftMouseUp | NSEventMaskRightMouseUp | NSEventMaskOtherMouseUp;

class KoanLibraryMouseMac final : public KoanLibraryMouse {
 public:
  explicit KoanLibraryMouseMac(NSWindow* window) : window_(window) {
    // (Like views::EventMonitorMac: the blocks check the weak pointer, as
    // another monitor may delete this while one runs.)
    base::WeakPtr<KoanLibraryMouseMac> weak_this = weak_factory_.GetWeakPtr();
    monitor_ = [NSEvent
        addLocalMonitorForEventsMatchingMask:kEvents
                                     handler:^NSEvent*(NSEvent* event) {
                                       if (weak_this) {
                                         weak_this->Update();
                                       }
                                       return event;
                                     }];
    void (^update)(NSNotification*) = ^(NSNotification* notification) {
      if (weak_this) {
        weak_this->Update();
      }
    };
    NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
    became_active_ =
        [center addObserverForName:NSApplicationDidBecomeActiveNotification
                            object:nil
                             queue:nil
                        usingBlock:update];
    resigned_active_ =
        [center addObserverForName:NSApplicationDidResignActiveNotification
                            object:nil
                             queue:nil
                        usingBlock:update];
  }

  ~KoanLibraryMouseMac() override {
    [NSEvent removeMonitor:monitor_];
    NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
    [center removeObserver:became_active_];
    [center removeObserver:resigned_active_];
    SetPassing(false);
  }

  // KoanLibraryMouse:
  void SetShownBounds(const gfx::Rect& shown) override {
    shown_ = shown;
    Update();
  }

 private:
  void Update() {
    NSWindow* window = window_;
    if (!window || !window.visible) {
      SetPassing(false);
      return;
    }
    // The pointer in the window's coordinates, from its top left (a control
    // widget's window has no frame: its content is all of it).
    const NSRect content = [window contentRectForFrameRect:window.frame];
    const NSPoint mouse = NSEvent.mouseLocation;
    SetPassing(LibraryPassesMouse(
        shown_,
        gfx::PointF(mouse.x - NSMinX(content), NSMaxY(content) - mouse.y),
        NSApp.active, NSEvent.pressedMouseButtons != 0, passing_));
  }

  void SetPassing(bool passing) {
    if (passing == passing_) {
      return;
    }
    passing_ = passing;
    if (NSWindow* window = window_) {
      window.ignoresMouseEvents = passing;
    }
  }

  NSWindow* __weak window_ = nil;
  gfx::Rect shown_;
  // Whether the window ignores the mouse now. (NativeWidgetMac sets it to NO
  // for a widget that takes events.)
  bool passing_ = false;
  id __strong monitor_ = nil;
  id __strong became_active_ = nil;
  id __strong resigned_active_ = nil;
  base::WeakPtrFactory<KoanLibraryMouseMac> weak_factory_{this};
};

}  // namespace

// static
std::unique_ptr<KoanLibraryMouse> KoanLibraryMouse::Create(
    gfx::NativeWindow window) {
  NSWindow* ns_window = window.GetNativeNSWindow();
  if (!ns_window) {
    return nullptr;
  }
  return std::make_unique<KoanLibraryMouseMac>(ns_window);
}

}  // namespace koan
