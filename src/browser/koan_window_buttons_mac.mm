// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_window_buttons.h"

#import <AppKit/AppKit.h>
#import <objc/runtime.h>

#include <cmath>
#include <initializer_list>

#include "ui/gfx/native_ui_types.h"
#include "ui/views/widget/widget.h"

namespace {

const char kControllerKey = 0;

void SetButtonsHidden(NSWindow* window, BOOL hidden) {
  for (NSWindowButton type :
       {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) {
    NSButton* button = [window standardWindowButton:type];
    if (button && button.hidden != hidden) {
      button.hidden = hidden;
    }
  }
}

}  // namespace

@interface KoanWindowButtonsController : NSObject
- (instancetype)initWithWindow:(NSWindow*)window;
- (void)setHidden:(BOOL)hidden;
- (void)setHidden:(BOOL)hidden
          offsetX:(CGFloat)offsetX
          centerY:(CGFloat)centerY;
- (void)detach;
@end

@implementation KoanWindowButtonsController {
  __weak NSWindow* window_;
  __weak NSView* observedClose_;
  __weak NSView* observedTbv_;
  __weak NSView* observedTbcv_;
  BOOL hidden_;
  CGFloat offsetX_;
  CGFloat centerY_;
  BOOL hasDefaults_;
  CGFloat defaultOriginX_;
  CGFloat defaultStep_;
  BOOL applying_;
}

- (instancetype)initWithWindow:(NSWindow*)window {
  if ((self = [super init])) {
    window_ = window;
    defaultStep_ = 23.0;
    NSNotificationCenter* nc = NSNotificationCenter.defaultCenter;
    [nc addObserver:self
           selector:@selector(onWindowEvent:)
               name:NSWindowDidResizeNotification
             object:window];
    [nc addObserver:self
           selector:@selector(onWindowEvent:)
               name:NSWindowDidBecomeKeyNotification
             object:window];
    [nc addObserver:self
           selector:@selector(onWindowEvent:)
               name:NSWindowDidResignKeyNotification
             object:window];
    [nc addObserver:self
           selector:@selector(onWindowEvent:)
               name:NSWindowDidChangeScreenNotification
             object:window];
    [nc addObserver:self
           selector:@selector(onWindowEvent:)
               name:NSWindowDidChangeBackingPropertiesNotification
             object:window];
    [nc addObserver:self
           selector:@selector(onWillEnterFullScreen:)
               name:NSWindowWillEnterFullScreenNotification
             object:window];
    [nc addObserver:self
           selector:@selector(onDidExitFullScreen:)
               name:NSWindowDidExitFullScreenNotification
             object:window];
    [nc addObserver:self
           selector:@selector(onWindowWillClose:)
               name:NSWindowWillCloseNotification
             object:window];
    [self observeViews];
  }
  return self;
}

- (void)dealloc {
  [self detach];
}

- (void)detach {
  [NSNotificationCenter.defaultCenter removeObserver:self];
  observedClose_ = nil;
  observedTbv_ = nil;
  observedTbcv_ = nil;
}

- (void)replaceObserved:(NSView* __weak*)slot withView:(NSView*)view {
  NSView* prev = *slot;
  if (prev == view) {
    return;
  }
  NSNotificationCenter* nc = NSNotificationCenter.defaultCenter;
  if (prev) {
    [nc removeObserver:self name:NSViewFrameDidChangeNotification object:prev];
  }
  *slot = view;
  if (view) {
    view.postsFrameChangedNotifications = YES;
    [nc addObserver:self
           selector:@selector(onViewFrameChanged:)
               name:NSViewFrameDidChangeNotification
             object:view];
  }
}

- (void)observeViews {
  NSWindow* win = window_;
  if (!win) {
    return;
  }
  NSButton* close = [win standardWindowButton:NSWindowCloseButton];
  NSView* tbv = close.superview;
  NSView* tbcv = tbv.superview;
  [self replaceObserved:&observedClose_ withView:close];
  [self replaceObserved:&observedTbv_ withView:tbv];
  [self replaceObserved:&observedTbcv_ withView:tbcv];
}

- (void)captureDefaultsIfNeeded {
  NSWindow* win = window_;
  if (hasDefaults_ || !win || (win.styleMask & NSWindowStyleMaskFullScreen)) {
    return;
  }
  NSButton* close = [win standardWindowButton:NSWindowCloseButton];
  NSButton* mini = [win standardWindowButton:NSWindowMiniaturizeButton];
  NSView* tbv = close.superview;
  NSView* tbcv = tbv.superview;
  NSView* theme = tbcv.superview;
  if (!close || !tbv || !tbcv || !theme || tbcv == win.contentView ||
      close.window != win || NSWidth(close.frame) <= 0 ||
      NSWidth(tbcv.frame) <= 0) {
    return;
  }
  const CGFloat closeX = [close convertRect:close.bounds toView:theme].origin.x;
  CGFloat step = 20.0;
  if (mini && mini.superview && mini.window == win) {
    const CGFloat miniX = [mini convertRect:mini.bounds toView:theme].origin.x;
    if (miniX > closeX + 8.0) {
      step = miniX - closeX;
    }
  }
  defaultOriginX_ = closeX;
  defaultStep_ = step;
  hasDefaults_ = YES;
}

- (void)setHidden:(BOOL)hidden {
  hidden_ = hidden;
  [self observeViews];
  [self captureDefaultsIfNeeded];
  [self applyLayout];
}

- (void)setHidden:(BOOL)hidden
          offsetX:(CGFloat)offsetX
          centerY:(CGFloat)centerY {
  hidden_ = hidden;
  offsetX_ = offsetX;
  centerY_ = centerY;
  [self observeViews];
  [self captureDefaultsIfNeeded];
  [self applyLayout];
}

- (void)applyLayout {
  NSWindow* win = window_;
  if (!win || applying_) {
    return;
  }
  applying_ = YES;
  if (win.styleMask & NSWindowStyleMaskFullScreen) {
    SetButtonsHidden(win, NO);
    applying_ = NO;
    return;
  }
  SetButtonsHidden(win, hidden_);
  [self captureDefaultsIfNeeded];
  if (centerY_ > 0 && hasDefaults_) {
    NSButton* close = [win standardWindowButton:NSWindowCloseButton];
    NSView* tbv = close.superview;
    NSView* tbcv = tbv.superview;
    NSView* theme = tbcv.superview;
    if (close && tbv && tbcv && theme && tbcv != win.contentView &&
        close.window == win && NSHeight(close.frame) > 0) {
      // Expand AppKit's titlebar wrapper downward when needed so traffic
      // lights lowered for the header or peek card stay inside tbv/tbcv bounds
      // for hitTest without adding an accessory view that blocks shell clicks.
      const CGFloat desiredH =
          std::ceil(centerY_ + NSHeight(close.frame) / 2.0 + 4.0);
      if (NSHeight(tbcv.frame) < desiredH) {
        const CGFloat tbcvY =
            theme.isFlipped ? 0.0 : (NSHeight(theme.bounds) - desiredH);
        tbcv.frame = NSMakeRect(0.0, tbcvY, NSWidth(theme.bounds), desiredH);
      }
      if (NSHeight(tbv.frame) < desiredH) {
        tbv.frame = NSMakeRect(0.0, 0.0, NSWidth(tbcv.bounds), desiredH);
      }
      int i = 0;
      for (NSWindowButton type :
           {NSWindowCloseButton, NSWindowMiniaturizeButton,
            NSWindowZoomButton}) {
        const int index = i++;
        NSButton* b = [win standardWindowButton:type];
        if (!b || !b.superview || b.window != win) {
          continue;
        }
        const CGFloat targetX = defaultOriginX_ + offsetX_ +
                                static_cast<CGFloat>(index) * defaultStep_;
        const CGFloat targetTop = centerY_ - NSHeight(b.frame) / 2.0;
        const CGFloat themeY =
            theme.isFlipped
                ? targetTop
                : (NSHeight(theme.bounds) - targetTop - NSHeight(b.frame));
        const NSRect rTheme =
            NSMakeRect(targetX, themeY, NSWidth(b.frame), NSHeight(b.frame));
        const NSRect rLocal = [b.superview convertRect:rTheme fromView:theme];
        if (std::abs(b.frame.origin.x - rLocal.origin.x) > 0.25 ||
            std::abs(b.frame.origin.y - rLocal.origin.y) > 0.25) {
          [b setFrameOrigin:rLocal.origin];
        }
      }
    }
  }
  applying_ = NO;
}

- (void)onViewFrameChanged:(NSNotification*)note {
  if (applying_) {
    return;
  }
  [self observeViews];
  [self applyLayout];
}

- (void)onWindowEvent:(NSNotification*)note {
  [self observeViews];
  [self applyLayout];
}

- (void)onWillEnterFullScreen:(NSNotification*)note {
  if (window_) {
    SetButtonsHidden(window_, NO);
  }
}

- (void)onDidExitFullScreen:(NSNotification*)note {
  [self observeViews];
  [self applyLayout];
  __weak KoanWindowButtonsController* weak_self = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    KoanWindowButtonsController* strong_self = weak_self;
    if (strong_self) {
      [strong_self observeViews];
      [strong_self applyLayout];
    }
  });
}

- (void)onWindowWillClose:(NSNotification*)note {
  [self detach];
}

@end

namespace koan {

namespace {

KoanWindowButtonsController* ControllerForWindow(NSWindow* window) {
  if (!window) {
    return nil;
  }
  KoanWindowButtonsController* controller =
      objc_getAssociatedObject(window, &kControllerKey);
  if (!controller) {
    controller = [[KoanWindowButtonsController alloc] initWithWindow:window];
    objc_setAssociatedObject(window, &kControllerKey, controller,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  return controller;
}

}  // namespace

void SetWindowButtonsHidden(views::Widget* widget, bool hidden) {
  NSWindow* window = widget && !widget->IsClosed()
                         ? widget->GetNativeWindow().GetNativeNSWindow()
                         : nil;
  [ControllerForWindow(window) setHidden:hidden];
}

void SetWindowButtonsLayout(views::Widget* widget,
                            bool hidden,
                            int offset_x,
                            int center_y) {
  NSWindow* window = widget && !widget->IsClosed()
                         ? widget->GetNativeWindow().GetNativeNSWindow()
                         : nil;
  [ControllerForWindow(window) setHidden:hidden
                                 offsetX:offset_x
                                 centerY:center_y];
}

}  // namespace koan
