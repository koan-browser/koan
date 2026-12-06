// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_active_profile_controller.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/download/bubble/download_bubble_ui_controller.h"
#include "chrome/browser/download/bubble/download_display_controller.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/extensions/extension_side_panel_manager.h"
#include "chrome/browser/ui/side_panel/side_panel_entry.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_id.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_key.h"
#include "chrome/browser/ui/side_panel/side_panel_enums.h"
#include "chrome/browser/ui/side_panel/side_panel_registry.h"
#include "chrome/browser/ui/side_panel/side_panel_ui.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/bookmarks/bookmark_bar_view.h"
#include "chrome/browser/ui/views/download/bubble/download_toolbar_ui_controller.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_active_profile.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_download_animation.h"
#include "koan/browser/ui/views/koan_omnibox_profile.h"
#include "koan/browser/ui/views/koan_profile_window.h"
#include "koan/browser/ui/views/koan_space_containers.h"
#include "koan/browser/ui/views/koan_workspaces.h"

namespace koan {

namespace {

// AddShownProfileChangedCallback()'s.
base::RepeatingClosureList& ShownProfileChangedCallbacks() {
  static base::NoDestructor<base::RepeatingClosureList> callbacks;
  return *callbacks;
}

}  // namespace

// koan_active_profile.h.
base::CallbackListSubscription AddShownProfileChangedCallback(
    base::RepeatingClosure callback) {
  return ShownProfileChangedCallbacks().Add(std::move(callback));
}

KoanActiveProfileController::KoanActiveProfileController(
    BrowserView* browser_view)
    : browser_view_(browser_view), profile_(browser_view->GetProfile()) {}

KoanActiveProfileController::~KoanActiveProfileController() = default;

void KoanActiveProfileController::OnAddedToWidget() {
  if (active_ || !real_profiles::IsEnabled() ||
      browser_view_->GetProfile()->IsOffTheRecord()) {
    return;
  }
  active_ = true;
  TabStripModel* tab_strip = browser_view_->browser()->GetTabStripModel();
  tab_strip->AddObserver(this);
  // A Space's profile set or changed, or loaded after the Space was made.
  if (KoanWorkspaceController* spaces =
          KoanWorkspaceController::FromTabStrip(tab_strip)) {
    spaces_changed_ = spaces->AddSpacesChangedCallback(base::BindRepeating(
        &KoanActiveProfileController::Update, base::Unretained(this)));
  }
  if (ProfileManager* profiles = g_browser_process->profile_manager()) {
    profile_manager_observation_.Observe(profiles);
  }
  Update();
}

void KoanActiveProfileController::OnBrowserViewDestroying() {
  if (!active_) {
    return;
  }
  active_ = false;
  spaces_changed_ = {};
  // The profile windows stay until this goes, after the window's views (the
  // bookmarks bar holds one).
  profile_observations_.RemoveAllObservations();
  profile_manager_observation_.Reset();
  browser_view_->browser()->GetTabStripModel()->RemoveObserver(this);
}

base::CallbackListSubscription
KoanActiveProfileController::AddProfileChangedCallback(
    base::RepeatingCallback<void(Profile*)> callback) {
  return profile_changed_.Add(std::move(callback));
}

void KoanActiveProfileController::Update() {
  if (!active_) {
    return;
  }
  Profile* profile = ActiveProfileOf(browser_view_->browser());
  Apply(profile);
  // Nothing when it already shows it.
  SetOmniboxProfile(browser_view_->GetLocationBarView(), profile);
}

BrowserWindowInterface* KoanActiveProfileController::ProfileWindow(
    Profile* profile) {
  BrowserWindowInterface* window = browser_view_->browser();
  if (!profile || profile == window->GetProfile()) {
    return window;
  }
  const auto it = std::ranges::find_if(
      profile_windows_, [&](const std::unique_ptr<KoanProfileWindow>& shown) {
        return shown->GetProfile() == profile;
      });
  if (it != profile_windows_.end()) {
    return it->get();
  }
  if (active_ && !profile_observations_.IsObservingSource(profile)) {
    profile_observations_.AddObservation(profile);
  }
  profile_windows_.push_back(
      std::make_unique<KoanProfileWindow>(window, profile));
  return profile_windows_.back().get();
}

void KoanActiveProfileController::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  // Browser::OnActiveTabChanged() (an observer since the window was made)
  // has restored the new tab's URL bar state; this swaps the URL bar's
  // profile under it in the same task.
  if (selection.active_tab_changed() ||
      change.type() == TabStripModelChange::kReplaced) {
    Update();
  }
}

void KoanActiveProfileController::OnProfileWillBeDestroyed(Profile* profile) {
  // Before its services go: back to the window's own, and its side panel
  // pages go now.
  if (profile == profile_) {
    Apply(browser_view_->GetProfile());
    ReloadProfileSidePanels();
  }
  // Nothing made over its window is left (the bar was handed back above).
  std::erase_if(profile_windows_,
                [&](const std::unique_ptr<KoanProfileWindow>& window) {
                  return window->GetProfile() == profile;
                });
  profile_observations_.RemoveObservation(profile);
}

void KoanActiveProfileController::OnProfileAdded(Profile* profile) {
  Update();
}

void KoanActiveProfileController::Apply(Profile* profile) {
  if (!profile || profile == profile_) {
    return;
  }
  profile_ = profile;
  if (profile != browser_view_->GetProfile() &&
      !profile_observations_.IsObservingSource(profile)) {
    profile_observations_.AddObservation(profile);
  }
  BrowserWindowInterface* browser = browser_view_->browser();

  SetOmniboxProfile(browser_view_->GetLocationBarView(), profile);

  // The bubble lists the profile's downloads; its button shows their state.
  if (DownloadToolbarUIController* toolbar =
          DownloadToolbarUIController::From(browser)) {
    if (DownloadBubbleUIController* bubble = toolbar->bubble_controller()) {
      DownloadDisplayController* display =
          bubble->GetDownloadDisplayController();
      // Its rows are the leaving profile's.
      if (display) {
        display->HideBubble();
      }
      bubble->SetProfileForKoan(profile);
      // Reads the button's state from the new update service, as after a
      // suspend.
      if (display) {
        display->OnResume();
      }
    }
  }

  if (auto* side_panel = extensions::ExtensionSidePanelManager::From(browser)) {
    side_panel->SetProfileForKoan(profile);
  }

  if (KoanBrowserViewController* controller =
          KoanBrowserViewController::From(browser_view_)) {
    if (KoanDownloadAnimation* animation = controller->download_animation()) {
      animation->ObserveDownloadsOf(profile);
    }
  }

  // The bookmarks bar lists the profile's bookmarks, and so do the folder
  // and context menus it opens from now on (#784).
  if (BookmarkBarView* bar = browser_view_->bookmark_bar()) {
    bar->SetBrowserForKoan(ProfileWindow(profile));
  }

  // Posted: the side panel's own tab-switch handling runs in this task.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&KoanActiveProfileController::ReloadProfileSidePanels,
                     weak_factory_.GetWeakPtr()));

  profile_changed_.Notify(profile);
  ShownProfileChangedCallbacks().Notify();
}

void KoanActiveProfileController::ReloadProfileSidePanels() {
  BrowserWindowInterface* browser = browser_view_->browser();
  SidePanelRegistry* registry = SidePanelRegistry::From(browser);
  SidePanelUI* side_panel = SidePanelUI::From(browser);
  if (!active_ || !registry || !side_panel) {
    return;
  }
  std::optional<SidePanelEntryId> shown;
  for (const SidePanelEntryId id :
       {SidePanelEntryId::kReadingList, SidePanelEntryId::kBookmarks,
        SidePanelEntryId::kHistory, SidePanelEntryId::kHistoryClusters}) {
    const SidePanelEntryKey key(id);
    SidePanelEntry* entry = registry->GetEntryForKey(key);
    if (!entry) {
      continue;
    }
    if (side_panel->IsSidePanelEntryShowing(key)) {
      shown = id;
    }
    entry->ClearCachedView();
  }
  if (!shown) {
    return;
  }
  // Closed at once (no animation: the panel's pages go now), then shown
  // again with its page made in the profile shown.
  side_panel->Close(SidePanelEntryHideReason::kSidePanelClosed,
                    /*suppress_animations=*/true);
  side_panel->Show(*shown, /*open_trigger=*/std::nullopt,
                   /*suppress_animations=*/true);
}

}  // namespace koan
