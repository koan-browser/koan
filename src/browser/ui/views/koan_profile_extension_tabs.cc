// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_profile_extension_tabs.h"

#include <optional>
#include <vector>

#include "base/files/file_path.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/extensions/window_controller.h"
#include "chrome/browser/extensions/window_controller_list.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/chrome_constants.h"
#include "chrome/common/extensions/api/tabs.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/web_contents.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/common/extension.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_workspaces.h"

namespace koan {

namespace {

Profile* ProfileOf(content::BrowserContext* context) {
  return context ? Profile::FromBrowserContext(context) : nullptr;
}

// A Koan profile's extensions: listed, not its Incognito profile.
bool IsHosted(const Profile* profile) {
  return profile && real_profiles::IsEnabled() && !profile->IsOffTheRecord() &&
         !real_profiles::DirOf(profile).empty();
}

// The host, Default, whose normal windows are Koan's windows (#749).
bool IsHost(const Profile* profile) {
  return profile && !profile->IsOffTheRecord() &&
         profile->GetBaseName() == base::FilePath(chrome::kInitialProfile);
}

// The profile whose registry holds `extension`, this very object.
Profile* OwnerOf(const extensions::Extension& extension) {
  ProfileManager* manager = g_browser_process->profile_manager();
  if (!manager) {
    return nullptr;
  }
  for (Profile* profile : manager->GetLoadedProfiles()) {
    if (profile->IsSystemProfile() || profile->IsGuestSession()) {
      continue;  // No extensions of their own.
    }
    const extensions::ExtensionRegistry* registry =
        extensions::ExtensionRegistry::Get(profile);
    if (registry &&
        registry->GetExtensionById(extension.id(),
                                   extensions::ExtensionRegistry::EVERYTHING) ==
            &extension) {
      return profile;
    }
  }
  return nullptr;
}

}  // namespace

bool ShowsWindowToExtensionsOf(BrowserWindowInterface* window,
                               content::BrowserContext* context) {
  return window && IsHosted(ProfileOf(context)) &&
         IsHost(window->GetProfile()) &&
         window->GetType() == BrowserWindowInterface::TYPE_NORMAL;
}

bool ShowsWindowToExtensionsOf(const extensions::WindowController* window,
                               content::BrowserContext* context) {
  // What the controller keeps: it is also asked while its window is being
  // destroyed (windows.onRemoved).
  return window && IsHosted(ProfileOf(context)) && IsHost(window->profile()) &&
         window->GetWindowTypeText() ==
             extensions::api::tabs::ToString(
                 extensions::api::tabs::WindowType::kNormal);
}

extensions::WindowController* FindWindowForExtensionsOf(
    content::BrowserContext* context,
    int window_id) {
  if (!IsHosted(ProfileOf(context))) {
    return nullptr;
  }
  for (extensions::WindowController* window :
       *extensions::WindowControllerList::GetInstance()) {
    if (window->GetWindowId() == window_id &&
        ShowsWindowToExtensionsOf(window, context)) {
      return window;
    }
  }
  return nullptr;
}

BrowserWindowInterface* LastActiveWindowForExtensionsOf(
    content::BrowserContext* context,
    BrowserWindowInterface* last_active) {
  if (!IsHosted(ProfileOf(context))) {
    return last_active;
  }
  BrowserWindowInterface* found = last_active;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* window) {
        if (window == last_active ||
            ShowsWindowToExtensionsOf(window, context)) {
          found = window;
          return false;  // Stop iterating.
        }
        return true;
      });
  return found;
}

Profile* WindowEventProfileFor(content::BrowserContext* context,
                               const extensions::WindowController* window) {
  return ShowsWindowToExtensionsOf(window, context) ? ProfileOf(context)
                                                    : window->profile();
}

bool HidesTabFromExtensionsOf(content::BrowserContext* context,
                              content::WebContents* contents) {
  if (!real_profiles::IsEnabled() || !context || !contents) {
    return false;
  }
  return ProfileOf(contents->GetBrowserContext())->GetOriginalProfile() !=
         ProfileOf(context)->GetOriginalProfile();
}

bool HidesTabFromExtension(const extensions::Extension* extension,
                           content::WebContents* contents) {
  if (!real_profiles::IsEnabled() || !extension || !contents) {
    return false;
  }
  Profile* owner = OwnerOf(*extension);
  return !owner || HidesTabFromExtensionsOf(owner, contents);
}

content::WebContents* TabUnlessHiddenFrom(
    const extensions::Extension* extension,
    content::BrowserContext* context,
    content::WebContents* contents) {
  return extension && HidesTabFromExtensionsOf(context, contents) ? nullptr
                                                                  : contents;
}

bool HidesGroupFromExtensionsOf(content::BrowserContext* context,
                                TabStripModel* model,
                                const tab_groups::TabGroupId& group) {
  if (!real_profiles::IsEnabled() || !context || !model) {
    return false;
  }
  Profile* profile = ProfileOf(context)->GetOriginalProfile();
  if (KoanWorkspaceController* spaces =
          KoanWorkspaceController::FromTabStrip(model)) {
    const std::optional<KoanWorkspaceController::SpaceInfo> space =
        spaces->GetSpace(group);
    if (space && !space->profile.empty()) {
      return space->profile != real_profiles::DirOf(profile);
    }
  }
  return model->profile()->GetOriginalProfile() != profile;
}

}  // namespace koan
