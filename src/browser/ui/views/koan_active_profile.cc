// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// The hooks of koan_active_profile.h for the downloads bubble, the extension
// side panel, the bookmarks bar and menus and the recently closed tabs
// (OmniboxProfileOf() is in koan_omnibox_profile.cc, TabDataProfile() in
// koan_space_containers.cc).

#include "koan/browser/ui/views/koan_active_profile.h"

#include "chrome/browser/download/bubble/download_bubble_ui_controller.h"
#include "chrome/browser/download/bubble/download_bubble_update_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/views/download/bubble/download_toolbar_ui_controller.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/sessions/core/tab_restore_types.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_active_profile_controller.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_profile_window.h"
#include "koan/browser/ui/views/koan_session_data.h"
#include "koan/browser/ui/views/koan_space_containers.h"

namespace koan {

namespace {

// The update service whose downloads `window`'s bubble shows, or null.
const DownloadBubbleUpdateService* BubbleServiceOf(
    BrowserWindowInterface* window) {
  DownloadToolbarUIController* toolbar =
      DownloadToolbarUIController::From(window);
  DownloadBubbleUIController* bubble =
      toolbar ? toolbar->bubble_controller() : nullptr;
  return bubble ? bubble->update_service() : nullptr;
}

}  // namespace

void ForEachDownloadBubbleWindow(
    Profile* profile,
    const DownloadBubbleUpdateService* service,
    base::FunctionRef<bool(BrowserWindowInterface*)> on_window) {
  if (!real_profiles::IsEnabled()) {
    ProfileBrowserCollection::GetForProfile(profile)->ForEach(on_window);
    return;
  }
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* window) {
        return BubbleServiceOf(window) != service || on_window(window);
      });
}

bool ShowsDownloadsOf(BrowserWindowInterface* window, Profile* profile) {
  return real_profiles::IsEnabled() && profile && BubbleServiceOf(window) &&
         BubbleServiceOf(window) ==
             DownloadBubbleUpdateServiceFactory::GetForProfile(profile);
}

Profile* ExtensionSidePanelProfile(BrowserWindowInterface* window,
                                   tabs::TabInterface* tab) {
  if (!real_profiles::IsEnabled()) {
    return window ? window->GetProfile()
                  : tab->GetBrowserWindowInterface()->GetProfile();
  }
  if (tab) {
    return Profile::FromBrowserContext(tab->GetContents()->GetBrowserContext());
  }
  return ActiveProfileOf(window);
}

BrowserWindowInterface* ActiveProfileWindowOf(BrowserWindowInterface* window) {
  if (!real_profiles::IsEnabled() || !window) {
    return window;
  }
  window = KoanProfileWindow::Unwrap(window);
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(window);
  KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  KoanActiveProfileController* active =
      controller ? controller->active_profile() : nullptr;
  return active ? active->ProfileWindow(active->profile()) : window;
}

bool HidesRecentlyClosedEntry(BrowserWindowInterface* window,
                              const sessions::tab_restore::Entry& entry) {
  return real_profiles::IsEnabled() && window &&
         entry.type == sessions::tab_restore::Type::TAB &&
         !IsClosedTabOfProfile(
             entry.extra_data,
             ActiveProfileOf(KoanProfileWindow::Unwrap(window)));
}

bool IsClosedTabOfProfile(const std::map<std::string, std::string>& data,
                          const Profile* profile) {
  const auto stored = data.find(kTabProfileSessionKey);
  return real_profiles::SpaceProfileIfListed(
             stored == data.end() ? std::string_view() : stored->second) ==
         real_profiles::DirOf(profile);
}

}  // namespace koan
