// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_profile_extension_tabs.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/files/file_path.h"
#include "base/no_destructor.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/extensions/window_controller.h"
#include "chrome/browser/extensions/window_controller_list.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/chrome_constants.h"
#include "chrome/common/extensions/api/tabs.h"
#include "components/tabs/public/tab_group.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/web_contents.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/common/extension.h"
#include "koan/browser/containers/koan_container_extensions.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_session_data.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_workspaces.h"

namespace koan {

// Closed tabs name their profile by folder, the host's by none
// (containers::IsOtherProfilesClosedTab()).
static_assert(std::string_view(chrome::kInitialProfile) ==
              containers::kHostProfileFolder);
static_assert(std::string_view(kTabProfileSessionKey) ==
              containers::kTabProfileKey);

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

// The profile folder (empty for Default) each Space had when it last had
// tabs, for when it has none: the moment it is made, and as it closes.
base::flat_map<tab_groups::TabGroupId, std::string>& KnownSpaceProfiles() {
  static base::NoDestructor<base::flat_map<tab_groups::TabGroupId, std::string>>
      known;
  return *known;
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

// The agent Spaces whose tabs run without their profile's extensions
// (#798), seen with tabs: hidden from every extension, also while empty.
base::flat_set<tab_groups::TabGroupId>& HiddenAgentSpaces() {
  static base::NoDestructor<base::flat_set<tab_groups::TabGroupId>> hidden;
  return *hidden;
}

}  // namespace

bool ShowsWindowToExtensionsOf(BrowserWindowInterface* window,
                               content::BrowserContext* context) {
  // (The tabs API's "normal" windows, as the controller's type text below.)
  return window && IsHosted(ProfileOf(context)) &&
         IsHost(window->GetProfile()) &&
         (window->GetType() == BrowserWindowInterface::TYPE_NORMAL ||
          window->GetType() == BrowserWindowInterface::TYPE_FLOATING);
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
  // An agent's tab without its profile's extensions, which none of them sees
  // either (#798).
  if (containers::HasAgentProcessesWithoutExtensions(contents)) {
    return true;
  }
  return ProfileOf(contents->GetBrowserContext())->GetOriginalProfile() !=
         ProfileOf(context)->GetOriginalProfile();
}

bool HidesTabFromLookupOf(content::BrowserContext* context,
                          content::WebContents* contents) {
  return !containers::IsWebUICall() &&
         HidesTabFromExtensionsOf(context, contents);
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
  KoanWorkspaceController* spaces =
      KoanWorkspaceController::FromTabStrip(model);
  if (!spaces) {
    return model->profile()->GetOriginalProfile() != profile;
  }
  const TabGroupModel* groups = model->group_model();
  const bool has_tabs = groups && groups->ContainsTabGroup(group) &&
                        !groups->GetTabGroup(group)->IsEmpty();
  base::flat_map<tab_groups::TabGroupId, std::string>& known =
      KnownSpaceProfiles();
  if (has_tabs) {
    const std::optional<KoanWorkspaceController::SpaceInfo> space =
        spaces->GetSpace(group);
    known[group] = space ? space->profile : std::string();
    // An agent's Space holds only the agent's tabs (IsAgentSpace()).
    if (IsAgentSpace(group) &&
        containers::HasAgentProcessesWithoutExtensions(
            model->GetWebContentsAt(static_cast<int>(
                groups->GetTabGroup(group)->ListTabs().start())))) {
      HiddenAgentSpaces().insert(group);
    }
  }
  if (HiddenAgentSpaces().contains(group)) {
    return true;
  }
  const auto it = known.find(group);
  if (it == known.end()) {
    return model->profile()->GetOriginalProfile() != profile;
  }
  return it->second != real_profiles::DirOf(profile);
}

}  // namespace koan
