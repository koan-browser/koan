// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_FRAMELESS_FRAME_VIEW_H_
#define KOAN_BROWSER_KOAN_FRAMELESS_FRAME_VIEW_H_

#include <memory>

namespace views {
class FrameView;
class Widget;
}  // namespace views

namespace koan {

// The frame of a shell window on Linux: it draws nothing, since the shell
// draws the whole window (sidebar, window buttons). The window's edges resize
// it; everything else goes to the client view, whose drag regions move it.
std::unique_ptr<views::FrameView> CreateFramelessFrameView(
    views::Widget* widget);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_FRAMELESS_FRAME_VIEW_H_
