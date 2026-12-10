// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_PROFILE_MENU_H_
#define KOAN_BROWSER_KOAN_PROFILE_MENU_H_

class BrowserWindowInterface;

namespace content {
class WebContents;
}

namespace ui {
class AcceleratorProvider;
}

namespace views {
class Widget;
}

namespace koan {

// The sidebar's Profile button (and the Incognito chip in its place) opens
// the app menu's profile submenu, the one under "Your Koan": customize and
// close this profile, the other profiles (a click switches to one), add a
// profile, the Guest profile and the profile manager, under a title row with
// this window's profile name and avatar. It is a native menu anchored on the
// button that closes on Escape or a click elsewhere, on Linux and the Mac.
//
// Where it opens: with screen coordinates (X11, the Mac) MenuController puts
// it above the button, starting at the button's left edge and reaching
// towards the page, and below only when the screen has no room above. On
// Wayland the compositor places it from Chromium's xdg_positioner request;
// upstream asks "below the anchor, flip if it does not fit" for every
// top-level menu, and Koan's menu_controller.cc hook asks "above the anchor,
// flip if it does not fit" for a kBubbleTop* anchor, so it opens above the
// button there too.
//
// A chosen command runs from a posted task, and the menu's models are
// released by another one after it, once the menu has closed: a command may
// close the window and destroy `shell`, which owns them.
//
// Chromium's profile bubble is not used: it opens below its anchor, off
// screen for a footer button, and it crashes in a window without a
// BrowserView once another profile exists (ProfileMenuView reads
// ColorProviderBrowserHelper, which only a BrowserView window has).
//
// `browser` is the shell's window, `accelerators` and `parent` its window
// (WebUIBrowserWindow), `shell` the shell's WebContents, which keeps the open
// menu. Returns false, showing nothing, when the window has no Profile button.
// Called from WebUIBrowserPageHandler::OpenProfileMenu().
// Note: .agents/notes/features/window-chrome.md
bool ShowProfileMenu(BrowserWindowInterface* browser,
                     ui::AcceleratorProvider* accelerators,
                     views::Widget* parent,
                     content::WebContents* shell);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_PROFILE_MENU_H_
