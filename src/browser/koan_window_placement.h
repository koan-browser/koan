// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_WINDOW_PLACEMENT_H_
#define KOAN_BROWSER_KOAN_WINDOW_PLACEMENT_H_

namespace views {
class Widget;
}  // namespace views

namespace koan {

// Moves a new top-level window onto a screen the user can see when no screen
// holds all of it (koan_window_placement_logic.h says where). The profile
// picker was placed wholly off the only screen on a Mac whose external
// display had been unplugged (issue #864): it is centred on the display that
// AppKit reports, so on the Mac the screens are the ones the window server
// shows now (CGGetActiveDisplayList), not the cached display list. Elsewhere
// they are display::Screen's displays; on Wayland the compositor places the
// window and a moved origin is ignored.
//
// Called from ProfilePickerView::Init() once the widget has its first bounds.
void MoveOntoVisibleScreen(views::Widget* widget);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_WINDOW_PLACEMENT_H_
