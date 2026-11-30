// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_TAB_STRIP_BATCH_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_TAB_STRIP_BATCH_H_

#include <cstddef>

namespace views {
class View;
}  // namespace views

namespace koan {

// Bulk tab changes: Clear, deleting a Space, closing many tabs (a window, the
// browser), restoring a session. Each change of one tab makes upstream's tab
// strip lay itself out again at once
// (TabCollectionAnimatingLayoutManager::OnLayoutChanged()), a pass over all
// of its tabs, so a bulk change was quadratic in the tabs: minutes with
// thousands of them (#674). While a batch of at least kMinTabs tabs is open,
// those layouts wait, and each tab strip that wanted one lays out once when
// the outermost batch ends, without animating. A smaller batch changes
// nothing, so closing a few tabs still animates.
class ScopedTabStripBatch {
 public:
  static constexpr size_t kMinTabs = 16;

  // `tabs`: how many tabs the batch changes.
  explicit ScopedTabStripBatch(size_t tabs);
  ScopedTabStripBatch(const ScopedTabStripBatch&) = delete;
  ScopedTabStripBatch& operator=(const ScopedTabStripBatch&) = delete;
  ~ScopedTabStripBatch();

 private:
  const bool open_;
};

// Lays the tab strips out at once again inside a batch, for code that needs
// the layout current right away (e.g. a group view the sidebar's rows leave,
// koan_sidebar_tabs.cc ForgetRows()). The layouts the batch held still run
// when it ends.
class ScopedTabStripLayoutNow {
 public:
  ScopedTabStripLayoutNow();
  ScopedTabStripLayoutNow(const ScopedTabStripLayoutNow&) = delete;
  ScopedTabStripLayoutNow& operator=(const ScopedTabStripLayoutNow&) = delete;
  ~ScopedTabStripLayoutNow();
};

// Hooks for TabCollectionAnimatingLayoutManager.
// OnLayoutChanged() of a tab strip's outermost manager, whose host `host`
// would lay out now: whether to leave that to the end of the open batch.
bool DefersTabStripLayout(views::View* host);
// AnimateAndDestroyChildView(): whether a closing tab fades out (gets a layer
// of its own, upstream's choice), or not, in a batch (the layout at its end
// doesn't animate).
bool AnimatesTabStripRemoval();

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_TAB_STRIP_BATCH_H_
