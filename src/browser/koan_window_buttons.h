// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_WINDOW_BUTTONS_H_
#define KOAN_BROWSER_KOAN_WINDOW_BUTTONS_H_

#include "build/build_config.h"

namespace views {
class Widget;
}

namespace koan {

// macOS: hides, shows, or repositions the window's traffic lights (AppKit's
// standard window buttons, which belong to the NSWindow and sit over the
// shell's top left). The shell asks for it while compact mode hides or peeks
// the sidebar ("koanSetWindowButtonsHidden" / "koanSetWindowButtonsLayout",
// koan_shell_events.cc). Elsewhere the window buttons are the shell's own, so
// it does nothing.
// Note: .agents/notes/features/window-chrome.md
#if BUILDFLAG(IS_MAC)
void SetWindowButtonsHidden(views::Widget* widget, bool hidden);
void SetWindowButtonsLayout(views::Widget* widget,
                            bool hidden,
                            int offset_x,
                            int center_y);
#else
inline void SetWindowButtonsHidden(views::Widget* widget, bool hidden) {}
inline void SetWindowButtonsLayout(views::Widget* widget,
                                   bool hidden,
                                   int offset_x,
                                   int center_y) {}
#endif

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_WINDOW_BUTTONS_H_
