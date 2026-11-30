// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_tab_strip_batch.h"

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

#include "base/check_op.h"
#include "base/no_destructor.h"
#include "ui/views/view.h"
#include "ui/views/view_tracker.h"

namespace koan {

namespace {

// The UI thread's batches (tab strips live there only).
struct BatchState {
  // Open batches (those of at least kMinTabs tabs).
  int open = 0;
  // Open ScopedTabStripLayoutNow scopes.
  int layout_now = 0;
  // The tab strips (their outermost animating containers) whose layout
  // waits for the end of the batch. Tracked: a window may close meanwhile.
  std::vector<std::unique_ptr<views::ViewTracker>> hosts;
};

BatchState& State() {
  static base::NoDestructor<BatchState> state;
  return *state;
}

}  // namespace

ScopedTabStripBatch::ScopedTabStripBatch(size_t tabs)
    : open_(tabs >= kMinTabs) {
  if (open_) {
    ++State().open;
  }
}

ScopedTabStripBatch::~ScopedTabStripBatch() {
  if (!open_) {
    return;
  }
  BatchState& state = State();
  CHECK_GT(state.open, 0);
  if (--state.open > 0) {
    return;
  }
  // Each layout held, once. (Taken first: a layout may start a batch.)
  std::vector<std::unique_ptr<views::ViewTracker>> hosts =
      std::exchange(state.hosts, {});
  for (const std::unique_ptr<views::ViewTracker>& host : hosts) {
    if (views::View* view = host->view()) {
      view->InvalidateLayout();
    }
  }
}

ScopedTabStripLayoutNow::ScopedTabStripLayoutNow() {
  ++State().layout_now;
}

ScopedTabStripLayoutNow::~ScopedTabStripLayoutNow() {
  CHECK_GT(State().layout_now, 0);
  --State().layout_now;
}

bool DefersTabStripLayout(views::View* host) {
  BatchState& state = State();
  if (!state.open || state.layout_now || !host) {
    return false;
  }
  if (std::ranges::none_of(state.hosts, [host](const auto& tracked) {
        return tracked->view() == host;
      })) {
    state.hosts.push_back(std::make_unique<views::ViewTracker>(host));
  }
  return true;
}

bool AnimatesTabStripRemoval() {
  return !State().open;
}

}  // namespace koan
