// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_window_buttons.h"

#import <AppKit/AppKit.h>

#include "ui/gfx/native_ui_types.h"
#include "ui/views/widget/widget.h"

namespace koan {

void SetWindowButtonsHidden(views::Widget* widget, bool hidden) {
  NSWindow* window = widget && !widget->IsClosed()
                         ? widget->GetNativeWindow().GetNativeNSWindow()
                         : nil;
  for (NSWindowButton type :
       {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) {
    NSButton* button = [window standardWindowButton:type];
    if (button.hidden != hidden) {
      button.hidden = hidden;
    }
  }
}

}  // namespace koan
