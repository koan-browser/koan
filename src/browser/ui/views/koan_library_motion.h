// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// Contains material ported from Zen Browser, Copyright the Zen Browser
// contributors (https://github.com/zen-browser/desktop), MPL-2.0:
//   ZenLibrary.mjs (the openProgress setter, animateProgress()'s spring)
// Koan's changes, Copyright 2026 The Koan Authors, are under the same
// licence.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_LIBRARY_MOTION_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_LIBRARY_MOTION_H_

#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"

namespace koan {

// How far Zen's open/close spring (stiffness 720, damping 47, mass 1.2) has
// taken the Library from where it started (0) towards where it goes (1) after
// `seconds`: slightly under-damped, settled after about 0.4 s.
double LibrarySpring(double seconds);

// What the Library's open progress (0 closed, 1 open, a little past either
// while a swipe rubber-bands it) does to the panel and the sidebar, as Zen's
// openProgress setter. Everything here is a compositor property (a layer's
// transform or opacity): nothing is laid out again as the progress changes.
struct LibraryMotion {
  // The panel's offset from where it is open, in pixels towards the
  // Library's edge of the window.
  float panel_offset = 0;
  float panel_opacity = 1;
  // The sidebar's offset towards the same edge, as a fraction of its width.
  float sidebar_offset = 0;
  // Its scale about its centre, and its opacity.
  float sidebar_scale = 1;
  float sidebar_opacity = 1;
};

// `panel_width`: the panel's. `sidebar_extent`: how far the sidebar reaches
// in from the Library's edge of the window (0 if it isn't shown).
// `compact`: compact mode hides the sidebar (Zen's #isCompactMode).
//
// The sidebar goes over the first third of the progress (Zen's
// min(1, progress * 3)):
// - in compact mode it slides out to its edge, and the panel slides in from
//   that edge behind it (Zen: translateX(-100% * (1 - progress))): the
//   sidebar collapses first, then the Library follows the progress;
// - otherwise it fades out and shrinks to 0.96 (Zen's scale and opacity)
//   while the panel grows out of it: its far edge goes from the sidebar's
//   edge to its own width with the progress and it fades in over the same
//   first third. Zen gets that look by moving the page aside by the panel's
//   width less the sidebar's (its far edge ends up where Koan's panel edge
//   is); Chromium draws the page in its own native surface, which layer
//   transforms don't move, so Koan's panel edge moves instead. With no
//   sidebar shown, the panel slides in as in compact mode.
LibraryMotion GetLibraryMotion(float progress,
                               float panel_width,
                               float sidebar_extent,
                               bool compact);

// The Library's width eases from one section's to another's (Zen's
// `transition: width 0.3s`). The widget is not resized on each step: moving a
// window's origin every frame (with the Library on the screen's right, its
// width grows towards the left) tears on the Mac, where the widget is a child
// NSWindow whose content at a new size only arrives in a later frame (#729).
// The widget takes the width the resize needs when it starts, and its layer's
// clip (GetLibraryClip()) shows the eased width.
//
// The widget's width while the panel's eases from `from` to `to`: the wider
// of the two, or `current` (the widget's width as the resize starts) if that
// is wider still (a resize that interrupts another). The widget is set to
// that once as the resize starts and to `to` once as it ends.
int GetLibraryResizeWidgetWidth(int current, int from, int to);

// The widget's width for a panel `width` wide: `resize_width` while the width
// eases if that is wider (GetLibraryResizeWidgetWidth(); 0 otherwise), and at
// least `fixed_width` (0 for none).
//
// On the Mac with the Library on the screen's right, KoanLibraryController
// keeps the widget at the widest the panel can be (95% of the window) for as
// long as it lives, so a section switch never changes its window's frame
// (#733). Its right edge stays put but its origin would move, and AppKit
// shows a child NSWindow's new frame and the content drawn for it in two
// separate updates (the GPU process commits the content, the browser the
// frame), in either order: for a frame the panel was drawn far from its
// place or not at all. With the frame fixed, only the clip changes, in the
// content. The page beside the panel gets its mouse through the window
// (LibraryPassesMouse()).
int GetLibraryWidgetWidth(int width, int resize_width, int fixed_width);

// The widget's bounds in the window's: `width` wide, as tall as `area` (the
// space the Library covers), against the Library's edge of the window.
gfx::Rect GetLibraryWidgetBounds(const gfx::Rect& area,
                                 int width,
                                 bool on_screen_right);

// What of the widget (`widget_size`) shows, in its own coordinates: the panel
// `width` wide from the Library's edge, less how far the open motion has
// moved it towards that edge (LibraryMotion::panel_offset; a rubber band
// past open doesn't take it past `width`). Empty when all of the widget
// shows, or none of the panel does (it is then beyond the widget's bounds,
// which mask it). The clip is on the widget's layer, so on Aura (Linux) it
// also bounds where the widget takes events (aura::WindowTargeter): the page
// beside the panel keeps its clicks up to the panel's edge.
gfx::Rect GetLibraryClip(const gfx::Size& widget_size,
                         int width,
                         float panel_offset,
                         bool on_screen_right);

// Whether the Library's window lets the mouse through to the browser window
// under it (macOS, where a layer's clip doesn't bound where a window takes
// events and views::Widget::SetShape() isn't implemented): while some of the
// window doesn't show the panel (`shown`, GetLibraryClip(); empty when all of
// it does or none of the panel does) and the pointer, in the window's
// coordinates, is outside what shows. Not while a button is held, which keeps
// it as it was (`passing`): a press goes on to its window until released. Not
// while Koan isn't the active app, when the pointer's moves may not reach it
// to say where the pointer is: its window then takes its events, as before.
bool LibraryPassesMouse(const gfx::Rect& shown,
                        const gfx::PointF& pointer,
                        bool active,
                        bool button_down,
                        bool passing);

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_LIBRARY_MOTION_H_
