// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// The hooks of koan_active_profile.h for the downloads bubble, the extension
// side panel, the bookmarks bar and menus, the bookmark manager, Bookmark All
// Tabs, the recently closed tabs and the Mac's menu bar (OmniboxProfileOf()
// is in koan_omnibox_profile.cc, TabDataProfile() in
// koan_space_containers.cc, AddShownProfileChangedCallback() in
// koan_active_profile_controller.cc).

#include "koan/browser/ui/views/koan_active_profile.h"

#include <memory>

#include "base/supports_user_data.h"
#include "chrome/browser/bookmarks/bookmark_merged_surface_service.h"
#include "chrome/browser/bookmarks/bookmark_merged_surface_service_factory.h"
#include "chrome/browser/download/bubble/download_bubble_ui_controller.h"
#include "chrome/browser/download/bubble/download_bubble_update_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/bookmarks/bookmarks_service_feature.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/download/bubble/download_toolbar_ui_controller.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/sessions/core/tab_restore_types.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_active_profile_controller.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_profile_window.h"
#include "koan/browser/ui/views/koan_session_data.h"
#include "koan/browser/ui/views/koan_space_containers.h"
#include "ui/base/unowned_user_data/unowned_user_data_host.h"
#include "ui/base/window_open_disposition.h"

namespace koan {

namespace {

// A Koan profile's own BookmarksServiceFeature, for the bookmark managers of
// its tabs in the host's windows (whose BrowserWindowFeatures make theirs over
// the host's bookmarks). Profile user data: it goes after the profile's
// services, and lets go of the bookmarks service when that goes (the
// feature's own BookmarkMergedSurfaceServiceBeingDeleted()).
class ProfileBookmarksServiceFeature : public base::SupportsUserData::Data {
 public:
  explicit ProfileBookmarksServiceFeature(BookmarkMergedSurfaceService* service)
      : feature_(service, host_) {}
  ProfileBookmarksServiceFeature(const ProfileBookmarksServiceFeature&) =
      delete;
  ProfileBookmarksServiceFeature& operator=(
      const ProfileBookmarksServiceFeature&) = delete;
  ~ProfileBookmarksServiceFeature() override = default;

  BookmarksServiceFeature* feature() { return &feature_; }

 private:
  // The feature registers itself here, as with a window's.
  ui::UnownedUserDataHost host_;
  BookmarksServiceFeature feature_;
};

const char kProfileBookmarksServiceFeatureKey[] =
    "koan_profile_bookmarks_service_feature";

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
         HidesClosedEntryOf(ActiveProfileOf(KoanProfileWindow::Unwrap(window)),
                            entry);
}

bool IsClosedTabOfProfile(const std::map<std::string, std::string>& data,
                          const Profile* profile) {
  const auto stored = data.find(kTabProfileSessionKey);
  return real_profiles::SpaceProfileIfListed(
             stored == data.end() ? std::string_view() : stored->second) ==
         real_profiles::DirOf(profile);
}

BookmarksServiceFeature* BookmarksServiceFeatureFor(
    BrowserWindowInterface* window,
    content::WebContents* contents) {
  Profile* profile = TabDataProfile(window, contents);
  if (profile == window->GetProfile()) {
    return BookmarksServiceFeature::From(window);
  }
  auto* data = static_cast<ProfileBookmarksServiceFeature*>(
      profile->GetUserData(kProfileBookmarksServiceFeatureKey));
  if (!data) {
    BookmarkMergedSurfaceService* service =
        BookmarkMergedSurfaceServiceFactory::GetForProfile(profile);
    if (!service) {
      return nullptr;
    }
    auto owned = std::make_unique<ProfileBookmarksServiceFeature>(service);
    data = owned.get();
    profile->SetUserData(kProfileBookmarksServiceFeatureKey, std::move(owned));
  }
  return data->feature();
}

Profile* BookmarkAllTabsProfile(BrowserWindowInterface* window) {
  return ActiveProfileWindowOf(window)->GetProfile();
}

bool LeavesOutOfBookmarkAllTabs(BrowserWindowInterface* window,
                                content::WebContents* contents) {
  return real_profiles::IsEnabled() && contents &&
         Profile::FromBrowserContext(contents->GetBrowserContext()) !=
             BookmarkAllTabsProfile(window);
}

int BookmarkAllTabsCount(BrowserWindowInterface* window) {
  TabStripModel* tabs = window->GetTabStripModel();
  int count = 0;
  for (int i = 0; i < tabs->count(); ++i) {
    if (!LeavesOutOfBookmarkAllTabs(window, tabs->GetWebContentsAt(i))) {
      ++count;
    }
  }
  return count;
}

bool HidesClosedEntryOf(const Profile* profile,
                        const sessions::tab_restore::Entry& entry) {
  return real_profiles::IsEnabled() &&
         entry.type == sessions::tab_restore::Type::TAB &&
         !IsClosedTabOfProfile(entry.extra_data, profile);
}

Profile* ClosedTabsProfileOf(Profile* profile) {
  if (!real_profiles::IsEnabled() || !profile ||
      real_profiles::DirOf(profile).empty() || profile->IsOffTheRecord()) {
    return profile;
  }
  Profile* host = real_profiles::GetHostProfile();
  return host ? host : profile;
}

bool RestoreActiveProfileTab(BrowserWindowInterface* window,
                             sessions::TabRestoreService* service,
                             sessions::LiveTabContext* context) {
  if (!real_profiles::IsEnabled()) {
    return false;
  }
  const sessions::TabRestoreService::Entries& entries = service->entries();
  for (const auto& entry : entries) {
    if (HidesRecentlyClosedEntry(window, *entry)) {
      continue;
    }
    if (entry == entries.front()) {
      return false;
    }
    // Restoring removes the entry: nothing of the list is read after.
    const SessionID id = entry->id;
    service->RestoreEntryById(context, id, WindowOpenDisposition::kUnknown);
    return true;
  }
  return false;
}

Profile* MenuBarProfile(BrowserWindowInterface* window, Profile* profile) {
  if (!real_profiles::IsEnabled() || !window || !profile) {
    return profile;
  }
  window = KoanProfileWindow::Unwrap(window);
  return window->GetProfile() == profile
             ? ActiveProfileWindowOf(window)->GetProfile()
             : profile;
}

}  // namespace koan
