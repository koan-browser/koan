// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// Contains material ported from Zen Browser, Copyright the Zen Browser
// contributors (https://github.com/zen-browser/desktop), MPL-2.0:
//   ZenLibrary.mjs (the values the tests check)
// Koan's changes, Copyright 2026 The Koan Authors, are under the same
// licence.

// What the Library's open progress does to the panel and the sidebar, with
// compact mode on and off, and Zen's spring; where its widget goes and what of
// it shows while its width eases between sections (#729).

#include "koan/browser/ui/views/koan_library_motion.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/geometry/cubic_bezier.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"

namespace koan {

namespace {

constexpr float kPanel = 418;
constexpr float kSidebar = 230;
// Downloads' and History's width, and Spaces' with three Spaces (#729).
constexpr int kNarrow = 418;
constexpr int kWide = 988;
// The window below the toolbar, from x = 0 to 1040.
constexpr gfx::Rect kArea(0, 40, 1040, 700);

// The widget's bounds and clip on each step of a resize from `from` to `to`
// (Zen's easing over 18 frames), as KoanLibraryController sets them, and
// once it has ended.
struct ResizeStep {
  gfx::Rect widget;
  gfx::Rect clip;
};
std::vector<ResizeStep> Resize(int from, int to, bool on_screen_right) {
  std::vector<ResizeStep> steps;
  const int widget_width = GetLibraryResizeWidgetWidth(from, from, to);
  const gfx::CubicBezier ease(0.36, 0.06, 0, 0.94);
  for (int frame = 0; frame <= 18; ++frame) {
    const int width = static_cast<int>(
        std::lround(from + (to - from) * ease.Solve(frame / 18.0)));
    const gfx::Rect widget =
        GetLibraryWidgetBounds(kArea, widget_width, on_screen_right);
    steps.push_back(
        {widget, GetLibraryClip(widget.size(), width, 0, on_screen_right)});
  }
  // Ended: the widget is the new width, all of it shown.
  const gfx::Rect widget = GetLibraryWidgetBounds(kArea, to, on_screen_right);
  steps.push_back(
      {widget, GetLibraryClip(widget.size(), to, 0, on_screen_right)});
  return steps;
}

// The part of the window that shows the panel.
gfx::Rect Shown(const ResizeStep& step) {
  gfx::Rect shown =
      step.clip.IsEmpty() ? gfx::Rect(step.widget.size()) : step.clip;
  shown.Offset(step.widget.OffsetFromOrigin());
  return shown;
}

}  // namespace

TEST(KoanLibraryMotionTest, SpringStartsAtRestAndSettlesAtTheTarget) {
  EXPECT_EQ(LibrarySpring(0), 0);
  EXPECT_EQ(LibrarySpring(-1), 0);
  // Slightly under-damped: past 1 a little, then settled by 0.45 s.
  double peak = 0;
  for (int ms = 0; ms <= 450; ms += 5) {
    peak = std::max(peak, LibrarySpring(ms / 1000.0));
  }
  EXPECT_GT(peak, 1);
  EXPECT_LT(peak, 1.02);
  EXPECT_NEAR(LibrarySpring(0.45), 1, 0.002);
  // Half way within the first tenth of a second.
  EXPECT_GT(LibrarySpring(0.1), 0.5);
}

TEST(KoanLibraryMotionTest, CompactModeCollapsesTheSidebarFirst) {
  const LibraryMotion closed = GetLibraryMotion(0, kPanel, kSidebar, true);
  EXPECT_EQ(closed.panel_offset, kPanel);
  EXPECT_EQ(closed.sidebar_offset, 0);
  // The sidebar is out of the way by a third of the progress, while the
  // panel has only come a third of the way in.
  const LibraryMotion third = GetLibraryMotion(1.f / 3, kPanel, kSidebar, true);
  EXPECT_FLOAT_EQ(third.sidebar_offset, 1);
  EXPECT_FLOAT_EQ(third.panel_offset, kPanel * 2 / 3);
  const LibraryMotion sixth = GetLibraryMotion(1.f / 6, kPanel, kSidebar, true);
  EXPECT_FLOAT_EQ(sixth.sidebar_offset, 0.5f);
  const LibraryMotion open = GetLibraryMotion(1, kPanel, kSidebar, true);
  EXPECT_EQ(open.panel_offset, 0);
  EXPECT_EQ(open.sidebar_offset, 1);
  // It slides; it doesn't fade or shrink, nor does the panel fade.
  for (const LibraryMotion& motion : {closed, sixth, third, open}) {
    EXPECT_EQ(motion.sidebar_opacity, 1);
    EXPECT_EQ(motion.sidebar_scale, 1);
    EXPECT_EQ(motion.panel_opacity, 1);
  }
}

TEST(KoanLibraryMotionTest, WithoutCompactModeTheSidebarGrowsIntoThePanel) {
  // Closed: the panel's far edge is at the sidebar's, unseen.
  const LibraryMotion closed = GetLibraryMotion(0, kPanel, kSidebar, false);
  EXPECT_EQ(closed.panel_offset, kPanel - kSidebar);
  EXPECT_EQ(closed.panel_opacity, 0);
  EXPECT_EQ(closed.sidebar_opacity, 1);
  EXPECT_EQ(closed.sidebar_scale, 1);
  EXPECT_EQ(closed.sidebar_offset, 0);
  // The edge moves out with the progress, as Zen's page edge does.
  const LibraryMotion half = GetLibraryMotion(0.5f, kPanel, kSidebar, false);
  EXPECT_FLOAT_EQ(half.panel_offset, (kPanel - kSidebar) / 2);
  // The sidebar has faded into the panel by a third of the way.
  const LibraryMotion sixth =
      GetLibraryMotion(1.f / 6, kPanel, kSidebar, false);
  EXPECT_FLOAT_EQ(sixth.sidebar_opacity, 0.5f);
  EXPECT_FLOAT_EQ(sixth.panel_opacity, 0.5f);
  EXPECT_FLOAT_EQ(sixth.sidebar_scale, 0.98f);
  EXPECT_EQ(half.sidebar_opacity, 0);
  EXPECT_EQ(half.panel_opacity, 1);
  EXPECT_FLOAT_EQ(half.sidebar_scale, 0.96f);
  const LibraryMotion open = GetLibraryMotion(1, kPanel, kSidebar, false);
  EXPECT_EQ(open.panel_offset, 0);
  EXPECT_EQ(open.sidebar_offset, 0);
}

TEST(KoanLibraryMotionTest, RubberBandAndEdgeCases) {
  // Past closed (a swipe's rubber band): the sidebar stays as it is.
  const LibraryMotion past_closed =
      GetLibraryMotion(-0.05f, kPanel, kSidebar, false);
  EXPECT_EQ(past_closed.sidebar_opacity, 1);
  EXPECT_EQ(past_closed.sidebar_scale, 1);
  EXPECT_EQ(past_closed.panel_opacity, 0);
  EXPECT_EQ(GetLibraryMotion(-0.05f, kPanel, kSidebar, true).sidebar_offset, 0);
  // Past open, the panel comes a little further in.
  EXPECT_LT(GetLibraryMotion(1.05f, kPanel, kSidebar, false).panel_offset, 0);
  // No sidebar shown: the panel slides in from the edge.
  const LibraryMotion no_sidebar = GetLibraryMotion(0.5f, kPanel, 0, false);
  EXPECT_FLOAT_EQ(no_sidebar.panel_offset, kPanel / 2);
  EXPECT_EQ(no_sidebar.panel_opacity, 1);
  // A sidebar as wide as the panel: it only cross-fades.
  EXPECT_EQ(GetLibraryMotion(0.5f, kPanel, kPanel + 10, false).panel_offset, 0);
}

TEST(KoanLibraryMotionTest, WidgetSitsAgainstTheLibrarysEdge) {
  EXPECT_EQ(GetLibraryWidgetBounds(kArea, kNarrow, false),
            gfx::Rect(0, 40, kNarrow, 700));
  EXPECT_EQ(GetLibraryWidgetBounds(kArea, kNarrow, true),
            gfx::Rect(1040 - kNarrow, 40, kNarrow, 700));
  // A resize keeps the wider width, also one a resize it interrupts had.
  EXPECT_EQ(GetLibraryResizeWidgetWidth(kNarrow, kNarrow, kWide), kWide);
  EXPECT_EQ(GetLibraryResizeWidgetWidth(kWide, kWide, kNarrow), kWide);
  EXPECT_EQ(GetLibraryResizeWidgetWidth(kWide, 700, kNarrow), kWide);
}

TEST(KoanLibraryMotionTest, ClipShowsThePanelFromTheLibrarysEdge) {
  const gfx::Size widget(kWide, 700);
  // All of it: no clip, as before a resize.
  EXPECT_TRUE(GetLibraryClip(widget, kWide, 0, false).IsEmpty());
  EXPECT_TRUE(GetLibraryClip(widget, kWide, 0, true).IsEmpty());
  EXPECT_EQ(GetLibraryClip(widget, kNarrow, 0, false),
            gfx::Rect(0, 0, kNarrow, 700));
  EXPECT_EQ(GetLibraryClip(widget, kNarrow, 0, true),
            gfx::Rect(kWide - kNarrow, 0, kNarrow, 700));
  // Sliding towards the edge, the panel's far edge comes in with it; a
  // pixel it partly covers shows.
  EXPECT_EQ(GetLibraryClip(widget, kNarrow, 100.5f, true),
            gfx::Rect(kWide - 318, 0, 318, 700));
  EXPECT_EQ(GetLibraryClip(gfx::Size(kNarrow, 700), kNarrow, 100, false),
            gfx::Rect(0, 0, 318, 700));
  // A rubber band past open doesn't show past the panel's width.
  EXPECT_EQ(GetLibraryClip(widget, kNarrow, -20, false),
            gfx::Rect(0, 0, kNarrow, 700));
  EXPECT_TRUE(
      GetLibraryClip(gfx::Size(kNarrow, 700), kNarrow, -20, false).IsEmpty());
  // Out of sight: the widget's bounds mask it.
  EXPECT_TRUE(GetLibraryClip(widget, kNarrow, kNarrow, true).IsEmpty());
}

// The widget is resized at most when a resize starts and when it ends, never
// on its steps, and what shows keeps to the Library's edge (#729).
TEST(KoanLibraryMotionTest, ResizeMovesTheWidgetOnceAndKeepsItsEdge) {
  for (const bool right : {false, true}) {
    for (const auto [from, to] :
         {std::pair(kNarrow, kWide), std::pair(kWide, kNarrow)}) {
      SCOPED_TRACE(testing::Message()
                   << "right " << right << " from " << from << " to " << to);
      const std::vector<ResizeStep> steps = Resize(from, to, right);
      const gfx::Rect before = GetLibraryWidgetBounds(kArea, from, right);
      int moves = steps.front().widget != before ? 1 : 0;
      for (size_t i = 1; i < steps.size(); ++i) {
        moves += steps[i].widget != steps[i - 1].widget;
      }
      EXPECT_EQ(moves, 1);
      // Growing, the widget takes the new width at once; shrinking, at the
      // end.
      EXPECT_EQ(steps.front().widget.width(), kWide);
      EXPECT_EQ(steps.back().widget, GetLibraryWidgetBounds(kArea, to, right));
      EXPECT_TRUE(steps.back().clip.IsEmpty());
      // The panel shows from the window's edge on its side, as wide as the
      // eased width, on every step.
      int last = from;
      for (const ResizeStep& step : steps) {
        const gfx::Rect shown = Shown(step);
        EXPECT_EQ(right ? shown.right() : shown.x(),
                  right ? kArea.right() : kArea.x());
        EXPECT_TRUE(from < to ? shown.width() >= last : shown.width() <= last);
        last = shown.width();
      }
      EXPECT_EQ(Shown(steps.front()).width(), from);
      EXPECT_EQ(last, to);
    }
  }
}

}  // namespace koan
