// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_WINDOW_FRAME_SYNC_MAC_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_WINDOW_FRAME_SYNC_MAC_H_

namespace koan {

// Shows a window's new size with content drawn at that size (#733). Call it
// in the same task as the views::Widget::SetBounds() that resized the window.
//
// -[NSWindow setFrame:] takes effect with the next Core Animation commit,
// while the window's compositor frame at the new size comes a frame or so
// later; meanwhile ui::DisplayCALayerTree keeps the old frame's content at the
// window's top left (its CALayerHost has kCALayerMaxXMargin). Chromium makes
// that commit wait for the new frame only for a user's live resize: with
// features::kAsyncLiveResize (on by default),
// NativeWidgetNSWindowBridge::UpdateWindowGeometry() no longer calls
// ui::CATransactionCoordinator::Synchronize() for other resizes. This calls
// it: the next commit waits, at most NativeWidgetNSWindowBridge's
// kUIPaintTimeout (500 ms), until every shown window has a frame at its
// content's size, so the new frame and the new content reach the screen
// together.
void ShowNextWindowResizeWithItsFrame();

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_WINDOW_FRAME_SYNC_MAC_H_
