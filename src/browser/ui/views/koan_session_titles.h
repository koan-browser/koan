// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_SESSION_TITLES_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_SESSION_TITLES_H_

#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"

class TabStripModel;

namespace content {
class WebContents;
}

namespace koan {

// Keeps a window's pages' titles in the session (#613). Upstream writes a
// navigation to the session when it commits, before its page has a title,
// and again only when the page's state or the session is rebuilt: a title
// set after the commit (most pages') may never be saved. Chromium loads every
// restored tab soon after a restart, so that is rarely seen; Koan leaves the
// tabs not shown unloaded, as Zen does, and their rows would show the URL
// until they load. So each tab's title changes are reported to the session
// (as an entry change, which SessionTabHelper writes).
class KoanSessionTitles : public TabStripModelObserver {
 public:
  explicit KoanSessionTitles(TabStripModel* model);
  KoanSessionTitles(const KoanSessionTitles&) = delete;
  KoanSessionTitles& operator=(const KoanSessionTitles&) = delete;
  ~KoanSessionTitles() override;

  // Reports `contents`' title changes to the session from now on.
  static void KeepTitlesOf(content::WebContents* contents);

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
};

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_SESSION_TITLES_H_
