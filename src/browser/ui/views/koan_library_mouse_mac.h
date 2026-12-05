// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_LIBRARY_MOUSE_MAC_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_LIBRARY_MOUSE_MAC_H_

#include <memory>

#include "ui/gfx/native_ui_types.h"

namespace gfx {
class Rect;
}  // namespace gfx

namespace koan {

// Lets the mouse through the Library's window beside its panel (macOS, #733).
// With the Library on the screen's right its window stays as wide as the
// widest panel (GetLibraryWidgetWidth()), and AppKit gives a window every
// event over its frame whatever its layer's clip shows. While the pointer is
// outside what shows of the panel this sets the window's ignoresMouseEvents,
// so the browser window under it gets the clicks, scrolls and hover; inside,
// the panel gets them (LibraryPassesMouse()). It looks again on each of the
// app's mouse moves and releases (a local event monitor, which sees them
// before they are dispatched), when Koan becomes or stops being the active
// app, and when what shows changes.
class KoanLibraryMouse {
 public:
  // Null if `window` isn't in this process.
  static std::unique_ptr<KoanLibraryMouse> Create(gfx::NativeWindow window);

  virtual ~KoanLibraryMouse() = default;

  // What of the window shows the panel, in the window's coordinates (from its
  // top left; GetLibraryClip()). Empty: the window takes all of its events.
  virtual void SetShownBounds(const gfx::Rect& shown) = 0;
};

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_LIBRARY_MOUSE_MAC_H_
