// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_session_titles.h"

#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"

namespace koan {

namespace {

// Reports one tab's title changes to the session, for its lifetime (in any
// window).
class TitleReporter : public content::WebContentsUserData<TitleReporter>,
                      public content::WebContentsObserver {
 public:
  ~TitleReporter() override = default;

  // content::WebContentsObserver:
  void TitleWasSet(content::NavigationEntry* entry) override {
    content::NavigationController& controller = web_contents()->GetController();
    // Only the page's committed entry: a pending one has no index in the
    // session, and the initial blank one isn't saved.
    if (!entry || entry != controller.GetLastCommittedEntry() ||
        entry->IsInitialEntry()) {
      return;
    }
    controller.NotifyEntryChanged(entry);
  }

 private:
  friend WebContentsUserData;
  explicit TitleReporter(content::WebContents* contents)
      : WebContentsUserData(*contents), WebContentsObserver(contents) {}

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(TitleReporter);

}  // namespace

KoanSessionTitles::KoanSessionTitles(TabStripModel* model) {
  model->AddObserver(this);
  for (int i = 0; i < model->count(); ++i) {
    KeepTitlesOf(model->GetWebContentsAt(i));
  }
}

KoanSessionTitles::~KoanSessionTitles() = default;

// static
void KoanSessionTitles::KeepTitlesOf(content::WebContents* contents) {
  if (contents) {
    TitleReporter::CreateForWebContents(contents);
  }
}

void KoanSessionTitles::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  if (change.type() == TabStripModelChange::kInserted) {
    for (const TabStripModelChange::ContentsWithIndex& inserted :
         change.GetInsert()->contents) {
      KeepTitlesOf(inserted.contents);
    }
  } else if (change.type() == TabStripModelChange::kReplaced) {
    // A discard's or a placeholder's new contents.
    KeepTitlesOf(change.GetReplace()->new_contents);
  }
}

}  // namespace koan
