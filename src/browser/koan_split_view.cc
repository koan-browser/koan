// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_split_view.h"

#include <algorithm>
#include <optional>

#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/tab_interface.h"

namespace koan {

namespace {

// The other selected tab when exactly two are selected, else the next tab
// after `active` that isn't split and is pinned as it is, wrapping; -1 when
// there is none.
int FindPartner(TabStripModel* model, int active) {
  const auto& selected = model->selection_model().selected_tabs();
  if (selected.size() == 2) {
    for (const auto& tab : selected) {
      const int index = model->GetIndexOfTab(tab.get());
      if (index != active && !model->GetTabAtIndex(index)->IsSplit()) {
        return index;
      }
    }
  }
  const bool pinned = model->IsTabPinned(active);
  for (int step = 1; step < model->count(); ++step) {
    const int index = (active + step) % model->count();
    if (!model->GetTabAtIndex(index)->IsSplit() &&
        model->IsTabPinned(index) == pinned) {
      return index;
    }
  }
  return -1;
}

}  // namespace

bool SplitActiveTab(BrowserWindowInterface* browser, bool stacked) {
  TabStripModel* model = browser ? browser->GetTabStripModel() : nullptr;
  if (!model || model->empty()) {
    return false;
  }
  const split_tabs::SplitTabLayout layout =
      stacked ? split_tabs::SplitTabLayout::kStacked
              : split_tabs::SplitTabLayout::kSideBySide;
  const int active = model->active_index();
  if (std::optional<split_tabs::SplitTabId> split =
          model->GetSplitForTab(active)) {
    model->UpdateSplitLayout(*split, layout);
    return true;
  }
  const int partner = FindPartner(model, active);
  if (partner < 0) {
    return false;
  }
  model->AddToNewSplit({active, partner},
                       split_tabs::SplitTabVisualData(layout),
                       split_tabs::SplitTabCreatedSource::kKeyboardShortcut);
  return true;
}

bool UnsplitActiveTab(BrowserWindowInterface* browser) {
  TabStripModel* model = browser ? browser->GetTabStripModel() : nullptr;
  if (!model || model->empty()) {
    return false;
  }
  std::optional<split_tabs::SplitTabId> split =
      model->GetSplitForTab(model->active_index());
  if (!split) {
    return false;
  }
  model->RemoveSplit(*split);
  return true;
}

void SetSplitRatio(BrowserWindowInterface* browser,
                   tabs::TabInterface* tab,
                   double ratio) {
  TabStripModel* model = browser ? browser->GetTabStripModel() : nullptr;
  if (!model || !tab || !tab->IsSplit()) {
    return;
  }
  model->UpdateSplitRatio(*tab->GetSplit(), std::clamp(ratio, 0.1, 0.9));
}

bool AreInSameSplit(content::WebContents* a, content::WebContents* b) {
  if (!a || !b) {
    return false;
  }
  const tabs::TabInterface* tab_a = tabs::TabInterface::MaybeGetFromContents(a);
  const tabs::TabInterface* tab_b = tabs::TabInterface::MaybeGetFromContents(b);
  return tab_a && tab_b && tab_a->IsSplit() &&
         tab_a->GetSplit() == tab_b->GetSplit();
}

}  // namespace koan
