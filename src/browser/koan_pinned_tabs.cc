// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_pinned_tabs.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/supports_user_data.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/resource_coordinator/lifecycle_unit_state.mojom.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_external.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_user_gesture_details.h"
#include "components/sessions/content/content_serialized_navigation_builder.h"
#include "components/sessions/content/content_serialized_navigation_driver.h"
#include "components/sessions/content/extended_info_handler.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/sessions/core/session_constants.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_details.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"

namespace koan {

namespace {

// The extended info key in the session file, and the entries' user data key.
constexpr char kPinnedUrlKey[] = "koan_pinned_url";

class PinnedUrlData : public base::SupportsUserData::Data {
 public:
  explicit PinnedUrlData(GURL url) : url_(std::move(url)) {}

  // Copied with the entry (a duplicated tab, a restored one).
  std::unique_ptr<base::SupportsUserData::Data> Clone() override {
    return std::make_unique<PinnedUrlData>(url_);
  }

  const GURL& url() const { return url_; }

 private:
  const GURL url_;
};

GURL EntryPinnedUrl(content::NavigationEntry* entry) {
  auto* data = static_cast<PinnedUrlData*>(entry->GetUserData(kPinnedUrlKey));
  return data ? data->url() : GURL();
}

void SetEntryPinnedUrl(content::NavigationEntry* entry, const GURL& url) {
  entry->SetUserData(kPinnedUrlKey, std::make_unique<PinnedUrlData>(url));
}

// Writes and reads the pinned URL with each navigation entry Chrome saves.
class PinnedUrlInfoHandler : public sessions::ExtendedInfoHandler {
 public:
  std::string GetExtendedInfo(content::NavigationEntry* entry) const override {
    const GURL url = EntryPinnedUrl(entry);
    return url.is_valid() ? url.spec() : std::string();
  }

  void RestoreExtendedInfo(const std::string& info,
                           content::NavigationEntry* entry) override {
    const GURL url(info);
    if (url.is_valid()) {
      SetEntryPinnedUrl(entry, url);
    }
  }
};

// Any entry's pinned URL (they all carry the same one), newest first.
GURL FindPinnedUrl(content::WebContents* contents) {
  content::NavigationController& controller = contents->GetController();
  for (int i = controller.GetEntryCount() - 1; i >= 0; --i) {
    const GURL url = EntryPinnedUrl(controller.GetEntryAtIndex(i));
    if (url.is_valid()) {
      return url;
    }
  }
  return GURL();
}

// Tells the session about entries [from, to) again, now with the pinned URL.
void SaveEntries(content::WebContents* contents, int from, int to) {
  SessionService* service = SessionServiceFactory::GetForProfileIfExisting(
      Profile::FromBrowserContext(contents->GetBrowserContext()));
  if (!service) {
    return;  // Incognito, or no session.
  }
  const SessionID window_id =
      sessions::SessionTabHelper::IdForWindowContainingTab(contents);
  const SessionID tab_id = sessions::SessionTabHelper::IdForTab(contents);
  if (!window_id.is_valid() || !tab_id.is_valid()) {
    return;
  }
  content::NavigationController& controller = contents->GetController();
  for (int i = std::max(from, 0); i < std::min(to, controller.GetEntryCount());
       ++i) {
    content::NavigationEntry* entry = controller.GetEntryAtIndex(i);
    if (entry->IsInitialEntry()) {
      continue;
    }
    service->UpdateTabNavigation(
        window_id, tab_id,
        sessions::ContentSerializedNavigationBuilder::FromNavigationEntry(
            i, entry));
  }
}

// Gives every entry of `contents` the pinned URL `url`, and saves the ones the
// session keeps (as SessionServiceBase::BuildCommandsForTab picks them).
void SetPinnedUrl(content::WebContents* contents, const GURL& url) {
  content::NavigationController& controller = contents->GetController();
  for (int i = 0; i < controller.GetEntryCount(); ++i) {
    SetEntryPinnedUrl(controller.GetEntryAtIndex(i), url);
  }
  const int current = controller.GetCurrentEntryIndex();
  SaveEntries(contents, current - sessions::gMaxPersistNavigationCount,
              current + sessions::gMaxPersistNavigationCount);
}

// Same page, ignoring the fragment (a web app's in-page state).
bool IsSamePage(const GURL& a, const GURL& b) {
  return a.GetWithoutRef() == b.GetWithoutRef();
}

void Unload(content::WebContents* contents) {
  if (auto* lifecycle =
          resource_coordinator::TabLifecycleUnitExternal::FromWebContents(
              contents)) {
    lifecycle->DiscardTab(::mojom::LifecycleUnitDiscardReason::EXTERNAL);
  }
}

// Per pinned tab: carries the pinned URL onto each new page, and unloads a
// tab sent back to its pinned URL once that page has loaded.
class PinnedTabHelper : public content::WebContentsObserver,
                        public content::WebContentsUserData<PinnedTabHelper> {
 public:
  ~PinnedTabHelper() override = default;

  // Unload the tab when its current load stops, unless it is selected first.
  void UnloadWhenLoaded() { unload_when_loaded_ = true; }

  // content::WebContentsObserver:
  void NavigationEntryCommitted(
      const content::LoadCommittedDetails& details) override {
    tabs::TabInterface* tab =
        tabs::TabInterface::MaybeGetFromContents(web_contents());
    if (!tab || !tab->IsPinned() || !details.entry ||
        EntryPinnedUrl(details.entry).is_valid()) {
      return;
    }
    const GURL url = FindPinnedUrl(web_contents());
    if (!url.is_valid()) {
      return;
    }
    // SessionTabHelper saved this entry a moment ago, without the URL.
    SetEntryPinnedUrl(details.entry, url);
    const int index =
        web_contents()->GetController().GetLastCommittedEntryIndex();
    SaveEntries(web_contents(), index, index + 1);
  }

  void DidStopLoading() override {
    if (!unload_when_loaded_) {
      return;
    }
    unload_when_loaded_ = false;
    // Not from inside the load's own notification.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&PinnedTabHelper::UnloadIfHidden,
                                  weak_factory_.GetWeakPtr()));
  }

  void OnVisibilityChanged(content::Visibility visibility) override {
    if (visibility == content::Visibility::VISIBLE) {
      unload_when_loaded_ = false;  // Selected again: keep it.
    }
  }

 private:
  friend class content::WebContentsUserData<PinnedTabHelper>;

  explicit PinnedTabHelper(content::WebContents* contents)
      : content::WebContentsObserver(contents),
        content::WebContentsUserData<PinnedTabHelper>(*contents) {}

  void UnloadIfHidden() {
    tabs::TabInterface* tab =
        tabs::TabInterface::MaybeGetFromContents(web_contents());
    if (tab && !tab->IsActivated() && !IsTabUnloaded(tab)) {
      Unload(web_contents());
    }
  }

  bool unload_when_loaded_ = false;
  base::WeakPtrFactory<PinnedTabHelper> weak_factory_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(PinnedTabHelper);

// The tab other than `tab` the user was on last.
tabs::TabInterface* MostRecentlyUsedOther(TabStripModel* model,
                                          tabs::TabInterface* tab) {
  tabs::TabInterface* best = nullptr;
  base::TimeTicks best_time;
  for (int i = 0; i < model->count(); ++i) {
    tabs::TabInterface* other = model->GetTabAtIndex(i);
    if (other == tab) {
      continue;
    }
    const base::TimeTicks time = other->GetContents()->GetLastActiveTimeTicks();
    if (!best || time > best_time) {
      best = other;
      best_time = time;
    }
  }
  return best;
}

}  // namespace

void RegisterPinnedTabSessionData() {
  sessions::ContentSerializedNavigationDriver::GetInstance()
      ->RegisterExtendedInfoHandler(kPinnedUrlKey,
                                    std::make_unique<PinnedUrlInfoHandler>());
}

bool HandleCloseTabCommand(BrowserWindowInterface* browser) {
  TabStripModel* model = browser->GetTabStripModel();
  tabs::TabInterface* tab = model ? model->GetActiveTab() : nullptr;
  // A multiple selection or a split closes as Chrome closes it.
  if (!tab || !tab->IsPinned() || tab->IsSplit() ||
      model->selection_model().size() > 1) {
    return false;
  }
  ClosePinnedTab(browser, tab);
  return true;
}

GURL GetPinnedUrl(tabs::TabInterface* tab) {
  if (!tab->IsPinned()) {
    return GURL();
  }
  return FindPinnedUrl(tab->GetContents());
}

void OnTabPinnedStateChanged(tabs::TabInterface* tab) {
  if (!tab->IsPinned()) {
    return;  // The entries keep the old URL; it means nothing unpinned.
  }
  content::WebContents* contents = tab->GetContents();
  SetPinnedUrl(contents, contents->GetLastCommittedURL());
  PinnedTabHelper::CreateForWebContents(contents);
}

void EnsurePinnedTab(tabs::TabInterface* tab) {
  if (!tab->IsPinned()) {
    return;
  }
  content::WebContents* contents = tab->GetContents();
  if (!FindPinnedUrl(contents).is_valid() &&
      contents->GetLastCommittedURL().is_valid()) {
    SetPinnedUrl(contents, contents->GetLastCommittedURL());
  }
  PinnedTabHelper::CreateForWebContents(contents);
}

bool IsTabUnloaded(tabs::TabInterface* tab) {
  content::WebContents* contents = tab->GetContents();
  return contents->WasDiscarded() || contents->GetController().NeedsReload();
}

void ClosePinnedTab(BrowserWindowInterface* browser, tabs::TabInterface* tab) {
  if (!tab->IsPinned()) {
    return;
  }
  EnsurePinnedTab(tab);
  content::WebContents* contents = tab->GetContents();
  TabStripModel* model = browser->GetTabStripModel();
  if (tab == model->GetActiveTab()) {
    tabs::TabInterface* next = MostRecentlyUsedOther(model, tab);
    if (!next) {
      ResetPinnedTab(tab);  // Nothing to switch to: stay, back home.
      return;
    }
    model->ActivateTabAt(model->GetIndexOfTab(next),
                         TabStripUserGestureDetails(
                             TabStripUserGestureDetails::GestureType::kOther));
  }
  // Away from its page, it goes back first (the page then shows its own
  // title and icon, and a restart restores it), then unloads.
  const GURL pinned_url = FindPinnedUrl(contents);
  if (pinned_url.is_valid() &&
      !IsSamePage(contents->GetLastCommittedURL(), pinned_url)) {
    ResetPinnedTab(tab);
    PinnedTabHelper::FromWebContents(contents)->UnloadWhenLoaded();
  } else if (!IsTabUnloaded(tab)) {
    Unload(contents);
  }
}

void ResetPinnedTab(tabs::TabInterface* tab) {
  const GURL url = GetPinnedUrl(tab);
  if (!url.is_valid()) {
    return;
  }
  content::NavigationController::LoadURLParams params(url);
  params.transition_type = ui::PAGE_TRANSITION_AUTO_BOOKMARK;
  tab->GetContents()->GetController().LoadURLWithParams(params);
}

}  // namespace koan
