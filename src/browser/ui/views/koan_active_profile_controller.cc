// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_active_profile_controller.h"

#include "base/functional/bind.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/download/bubble/download_bubble_ui_controller.h"
#include "chrome/browser/download/bubble/download_display_controller.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/extensions/extension_side_panel_manager.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/download/bubble/download_toolbar_ui_controller.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_download_animation.h"
#include "koan/browser/ui/views/koan_omnibox_profile.h"
#include "koan/browser/ui/views/koan_space_containers.h"
#include "koan/browser/ui/views/koan_workspaces.h"

namespace koan {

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
  profile_observation_.Reset();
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
  // Before its services go: back to the window's own.
  Apply(browser_view_->GetProfile());
}

void KoanActiveProfileController::OnProfileAdded(Profile* profile) {
  Update();
}

void KoanActiveProfileController::Apply(Profile* profile) {
  if (!profile || profile == profile_) {
    return;
  }
  profile_ = profile;
  profile_observation_.Reset();
  if (profile != browser_view_->GetProfile()) {
    profile_observation_.Observe(profile);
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

  profile_changed_.Notify(profile);
}

}  // namespace koan
