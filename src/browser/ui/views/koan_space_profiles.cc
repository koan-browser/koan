// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_space_profiles.h"

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/i18n/case_conversion.h"
#include "base/location.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_group_theme.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/tab_groups/tab_group_color.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/ui_util.h"
#include "extensions/common/extension.h"
#include "koan/browser/containers/koan_agent_containers.h"
#include "koan/browser/containers/koan_container_extensions.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_container_proxies.h"
#include "koan/browser/containers/koan_containers.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_page_notifications.h"
#include "koan/browser/ui/views/koan_pinned_tabs.h"
#include "koan/browser/ui/views/koan_space_extensions.h"
#include "koan/browser/ui/views/koan_space_profile_menu.h"
#include "koan/browser/ui/views/koan_space_tunnels.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_tab_auto_closer.h"
#include "koan/browser/ui/views/koan_window_sync.h"
#include "koan/browser/ui/views/koan_workspaces.h"

namespace koan {

namespace {

// Only the user's own regular profile has Spaces' profiles (none in
// Incognito, a guest window or an agent's hidden profile).
bool HasSpaceProfiles(Profile* profile) {
  return profile && !profile->IsOffTheRecord() && profile->IsRegularProfile();
}

// `id` if it is one of the profile's listed containers.
std::optional<containers::ContainerId> ListedProfile(Profile* profile,
                                                     const std::string& id) {
  if (!HasSpaceProfiles(profile)) {
    return std::nullopt;
  }
  return containers::ListedSpaceContainer(
      profile->GetPrefs()->GetList(prefs::kUserContainers), id);
}

// Firefox's names for its container colours (UserContainerColors()' order).
const char* ColorName(tab_groups::TabGroupColorId color) {
  switch (color) {
    case tab_groups::TabGroupColorId::kBlue:
      return "Blue";
    case tab_groups::TabGroupColorId::kCyan:
      return "Turquoise";
    case tab_groups::TabGroupColorId::kGreen:
      return "Green";
    case tab_groups::TabGroupColorId::kYellow:
      return "Yellow";
    case tab_groups::TabGroupColorId::kOrange:
      return "Orange";
    case tab_groups::TabGroupColorId::kRed:
      return "Red";
    case tab_groups::TabGroupColorId::kPink:
      return "Pink";
    case tab_groups::TabGroupColorId::kPurple:
      return "Purple";
    default:
      return "Colour";
  }
}

// Runs `visit` on every window of `profile` that has Spaces.
template <typename Visit>
void ForEachSpacesWindow(Profile* profile, Visit visit) {
  ProfileBrowserCollection::GetForProfile(profile)->ForEach(
      [&](BrowserWindowInterface* browser) {
        if (KoanWorkspaceController* spaces =
                KoanWorkspaceController::FromTabStrip(
                    browser->GetTabStripModel())) {
          visit(*spaces);
        }
        return true;
      });
}

// The extensions of `off` that the Extensions... dialog lists
// (koan_space_extensions.cc: installed, enabled or not, no themes), by name.
std::vector<SpaceProfileInfo::OffExtension> OffExtensions(
    Profile* profile,
    const std::set<std::string>& off) {
  std::vector<SpaceProfileInfo::OffExtension> listed;
  extensions::ExtensionRegistry* registry =
      extensions::ExtensionRegistry::Get(profile);
  for (const std::string& id : off) {
    const extensions::Extension* extension = registry->GetExtensionById(
        id, extensions::ExtensionRegistry::ENABLED |
                extensions::ExtensionRegistry::DISABLED);
    if (extension && !extension->is_theme() &&
        extensions::ui_util::ShouldDisplayInExtensionSettings(*extension)) {
      listed.push_back(
          {.id = id, .name = base::UTF8ToUTF16(extension->name())});
    }
  }
  std::ranges::sort(listed, [](const SpaceProfileInfo::OffExtension& a,
                               const SpaceProfileInfo::OffExtension& b) {
    return base::i18n::ToLower(a.name) < base::i18n::ToLower(b.name);
  });
  return listed;
}

base::flat_map<std::string, int64_t> ComputeSizes(
    std::vector<std::pair<std::string, base::FilePath>> paths) {
  std::vector<std::pair<std::string, int64_t>> sizes;
  for (const auto& [id, path] : paths) {
    sizes.emplace_back(id, path.empty() ? 0 : base::ComputeDirectorySize(path));
  }
  return base::flat_map<std::string, int64_t>(std::move(sizes));
}

// Koan's real profiles (#749): only the user's regular profile, the host,
// lists and changes them.
bool HasRealProfiles(Profile* profile) {
  return HasSpaceProfiles(profile) && real_profiles::IsEnabled();
}

// `id` if it is a listed real profile's folder.
std::optional<std::string> ListedRealProfile(Profile* profile,
                                             const std::string& id) {
  if (!HasRealProfiles(profile) || !real_profiles::FindProfile(id)) {
    return std::nullopt;
  }
  return id;
}

// The real profile a tab's page is in (its folder; empty for Default).
std::string RealProfileOf(content::WebContents* contents) {
  return real_profiles::DirOf(
      Profile::FromBrowserContext(contents->GetBrowserContext()));
}

std::vector<SpaceProfileInfo> GetRealSpaceProfiles(Profile* profile) {
  std::vector<SpaceProfileInfo> profiles;
  for (const real_profiles::KoanProfile& listed :
       real_profiles::GetProfiles()) {
    SpaceProfileInfo info;
    info.id = listed.dir;
    info.name = listed.name;
    info.color = static_cast<int>(listed.color);
    info.real = true;
    profiles.push_back(std::move(info));
  }
  const auto find = [&profiles](const std::string& id) -> SpaceProfileInfo* {
    for (SpaceProfileInfo& info : profiles) {
      if (info.id == id) {
        return &info;
      }
    }
    return nullptr;
  };
  ForEachSpacesWindow(profile, [&](KoanWorkspaceController& spaces) {
    for (const KoanWorkspaceController::SpaceInfo& space : spaces.GetSpaces()) {
      SpaceProfileInfo* info = find(space.profile);
      if (info && !std::ranges::contains(info->spaces, space.name)) {
        info->spaces.push_back(space.name);
      }
    }
  });
  // (None until a Space's tabs open in its profile, #750.)
  ProfileBrowserCollection::GetForProfile(profile)->ForEach(
      [&](BrowserWindowInterface* browser) {
        TabStripModel* tab_strip = browser->GetTabStripModel();
        for (int i = 0; tab_strip && i < tab_strip->count(); ++i) {
          content::WebContents* contents = tab_strip->GetWebContentsAt(i);
          if (IsEmptyTab(tab_strip->GetTabAtIndex(i)) ||
              IsWindowSyncPlaceholder(contents)) {
            continue;
          }
          if (SpaceProfileInfo* info = find(RealProfileOf(contents))) {
            tabs::TabInterface* tab = tab_strip->GetTabAtIndex(i);
            ++info->open_tabs;
            info->essentials += tab->IsPinned();
            info->pinned_tabs += IsPinnedInSpace(tab);
          }
        }
        return true;
      });
  return profiles;
}

bool DeleteRealSpaceProfile(Profile* profile,
                            const std::string& dir,
                            base::OnceClosure done) {
  // 1. Its Spaces go back to Default in every window.
  ForEachSpacesWindow(profile, [&](KoanWorkspaceController& spaces) {
    for (const KoanWorkspaceController::SpaceInfo& space : spaces.GetSpaces()) {
      if (space.profile == dir) {
        spaces.SetSpaceProfile(space.id, std::string(),
                               KoanWorkspaceController::SpaceTabs::kKeep);
      }
    }
  });
  // 2. Its tabs in Koan's windows close, without a Recently Closed entry:
  // their profile is going.
  std::vector<tabs::TabHandle> tabs;
  ProfileBrowserCollection::GetForProfile(profile)->ForEach(
      [&](BrowserWindowInterface* browser) {
        TabStripModel* tab_strip = browser->GetTabStripModel();
        for (int i = 0; tab_strip && i < tab_strip->count(); ++i) {
          if (RealProfileOf(tab_strip->GetWebContentsAt(i)) == dir) {
            tabs.push_back(tab_strip->GetTabAtIndex(i)->GetHandle());
          }
        }
        return true;
      });
  for (const tabs::TabHandle& handle : tabs) {
    tabs::TabInterface* tab = handle.Get();
    BrowserWindowInterface* browser =
        tab ? tab->GetBrowserWindowInterface() : nullptr;
    if (!browser) {
      continue;
    }
    TabStripModel* tab_strip = browser->GetTabStripModel();
    const int index = tab_strip->GetIndexOfTab(tab);
    if (index != TabStripModel::kNoTab) {
      tab_strip->CloseWebContentsAt(index, TabCloseTypes::CLOSE_NONE);
    }
  }
  // 3. Out of the list, and Chromium deletes it, folder and all.
  if (!real_profiles::DeleteProfile(dir)) {
    return false;
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(FROM_HERE,
                                                           std::move(done));
  return true;
}

}  // namespace

SpaceProfileInfo::SpaceProfileInfo() = default;
SpaceProfileInfo::SpaceProfileInfo(const SpaceProfileInfo&) = default;
SpaceProfileInfo& SpaceProfileInfo::operator=(const SpaceProfileInfo&) =
    default;
SpaceProfileInfo::~SpaceProfileInfo() = default;

std::vector<SpaceProfileInfo> GetSpaceProfiles(Profile* profile) {
  std::vector<SpaceProfileInfo> profiles;
  if (!HasSpaceProfiles(profile)) {
    return profiles;
  }
  if (HasRealProfiles(profile)) {
    return GetRealSpaceProfiles(profile);
  }
  const base::ListValue& list =
      profile->GetPrefs()->GetList(prefs::kUserContainers);
  // (None yet: no runtime state either, and the switch isn't applied yet.)
  const containers::ContainerProxies* proxies =
      containers::ContainerProxies::Find(profile);
  for (const containers::UserContainer& container :
       GetUserContainers(profile)) {
    SpaceProfileInfo info;
    info.id = containers::Serialize(container.id);
    info.name = container.name;
    info.color = static_cast<int>(container.color);
    if (container.proxy && container.proxy->is_ssh()) {
      info.proxy_ssh = container.proxy->ssh;
      const KoanSpaceTunnels* tunnels = KoanSpaceTunnels::Find(profile);
      if (const std::optional<KoanSpaceTunnels::Status> status =
              tunnels ? tunnels->StatusFor(info.id) : std::nullopt) {
        info.proxy_state = KoanSpaceTunnels::DescribeState(*status);
      }
    } else if (container.proxy) {
      info.proxy = container.proxy->server;
    }
    const std::optional<containers::RuntimeProxy> now =
        proxies ? proxies->ProxyFor(container.id) : std::nullopt;
    info.proxy_disconnected = now && !now->connected();
    info.extensions_off =
        OffExtensions(profile, containers::ExtensionsOffIn(list, container.id));
    profiles.push_back(std::move(info));
  }
  const auto find = [&profiles](const std::string& id) -> SpaceProfileInfo* {
    for (SpaceProfileInfo& info : profiles) {
      if (info.id == id) {
        return &info;
      }
    }
    return nullptr;
  };
  // Every window shows the same Spaces (window sync): each name once.
  ForEachSpacesWindow(profile, [&](KoanWorkspaceController& spaces) {
    for (const KoanWorkspaceController::SpaceInfo& space : spaces.GetSpaces()) {
      SpaceProfileInfo* info = find(space.container);
      if (info && !std::ranges::contains(info->spaces, space.name)) {
        info->spaces.push_back(space.name);
      }
    }
  });
  ProfileBrowserCollection::GetForProfile(profile)->ForEach(
      [&](BrowserWindowInterface* browser) {
        TabStripModel* tab_strip = browser->GetTabStripModel();
        for (int i = 0; tab_strip && i < tab_strip->count(); ++i) {
          // (A Space's empty tab isn't a tab the user sees, and a synced
          // Essential or pinned tab counts once, where its page is.)
          if (IsEmptyTab(tab_strip->GetTabAtIndex(i)) ||
              IsWindowSyncPlaceholder(tab_strip->GetWebContentsAt(i))) {
            continue;
          }
          const std::optional<containers::ContainerId> container =
              containers::ContainerOf(tab_strip->GetWebContentsAt(i));
          if (SpaceProfileInfo* info =
                  container ? find(containers::Serialize(*container))
                            : nullptr) {
            tabs::TabInterface* tab = tab_strip->GetTabAtIndex(i);
            ++info->open_tabs;
            info->essentials += tab->IsPinned();
            info->pinned_tabs += IsPinnedInSpace(tab);
          }
        }
        return true;
      });
  return profiles;
}

std::vector<SpaceProfileColor> GetSpaceProfileColors() {
  std::vector<SpaceProfileColor> colors;
  for (tab_groups::TabGroupColorId color : containers::UserContainerColors()) {
    colors.push_back({.color = static_cast<int>(color),
                      .name = ColorName(color),
                      .dot = GetTabGroupContextMenuColorId(color)});
  }
  return colors;
}

void GetSpaceProfileSizes(
    Profile* profile,
    base::OnceCallback<void(base::flat_map<std::string, int64_t>)> done) {
  std::vector<std::pair<std::string, base::FilePath>> paths;
  if (HasRealProfiles(profile)) {
    for (const real_profiles::KoanProfile& listed :
         real_profiles::GetProfiles()) {
      paths.emplace_back(listed.dir, real_profiles::PathOf(listed.dir));
    }
  } else if (HasSpaceProfiles(profile)) {
    for (const containers::UserContainer& container :
         GetUserContainers(profile)) {
      // (Loading it is what Chromium's partition garbage collection does
      // with every saved container too, LoadSavedContainers().)
      content::StoragePartition* partition = profile->GetStoragePartition(
          containers::PartitionConfigFor(profile, container.id),
          /*can_create=*/true);
      paths.emplace_back(containers::Serialize(container.id),
                         partition ? partition->GetPath() : base::FilePath());
    }
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&ComputeSizes, std::move(paths)), std::move(done));
}

bool ShowSpaceProfileExtensions(Profile* profile,
                                content::WebContents* from,
                                const std::string& id) {
  // (A real profile has extensions of its own, #753.)
  if (HasRealProfiles(profile) || !ListedProfile(profile, id)) {
    return false;
  }
  // A Space of `spaces` that uses it.
  const auto space_of = [&id](KoanWorkspaceController& spaces)
      -> std::optional<tab_groups::TabGroupId> {
    for (const KoanWorkspaceController::SpaceInfo& space : spaces.GetSpaces()) {
      if (space.container == id) {
        return space.id;
      }
    }
    return std::nullopt;
  };
  tabs::TabInterface* tab =
      from ? tabs::TabInterface::MaybeGetFromContents(from) : nullptr;
  BrowserWindowInterface* own =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  if (KoanWorkspaceController* spaces =
          own ? KoanWorkspaceController::FromTabStrip(own->GetTabStripModel())
              : nullptr) {
    if (const std::optional<tab_groups::TabGroupId> space = space_of(*spaces)) {
      ShowSpaceExtensions(spaces, *space);
      return true;
    }
  }
  bool shown = false;
  ForEachSpacesWindow(profile, [&](KoanWorkspaceController& spaces) {
    if (shown) {
      return;
    }
    if (const std::optional<tab_groups::TabGroupId> space = space_of(spaces)) {
      ShowSpaceExtensions(&spaces, *space);
      shown = true;
    }
  });
  return shown;
}

std::optional<std::string> CreateSpaceProfile(Profile* profile,
                                              const std::u16string& name) {
  if (!HasRealProfiles(profile)) {
    return std::nullopt;
  }
  return real_profiles::CreateProfile(name);
}

bool RenameSpaceProfile(Profile* profile,
                        const std::string& id,
                        const std::u16string& name) {
  if (HasRealProfiles(profile)) {
    return ListedRealProfile(profile, id) &&
           real_profiles::RenameProfile(id, name);
  }
  const std::optional<containers::ContainerId> container =
      ListedProfile(profile, id);
  if (!container) {
    return false;
  }
  ScopedListPrefUpdate update(profile->GetPrefs(), prefs::kUserContainers);
  return containers::RenameUserContainer(update.Get(), *container, name);
}

bool SetSpaceProfileColor(Profile* profile, const std::string& id, int color) {
  if (HasRealProfiles(profile)) {
    return ListedRealProfile(profile, id) && color >= 0 &&
           color < static_cast<int>(tab_groups::TabGroupColorId::kNumEntries) &&
           real_profiles::SetProfileColor(
               id, static_cast<tab_groups::TabGroupColorId>(color));
  }
  const std::optional<containers::ContainerId> container =
      ListedProfile(profile, id);
  if (!container || color < 0 ||
      color >= static_cast<int>(tab_groups::TabGroupColorId::kNumEntries)) {
    return false;
  }
  ScopedListPrefUpdate update(profile->GetPrefs(), prefs::kUserContainers);
  return containers::SetUserContainerColor(
      update.Get(), *container,
      static_cast<tab_groups::TabGroupColorId>(color));
}

bool ClearSpaceProfileData(Profile* profile,
                           const std::string& id,
                           base::OnceClosure done) {
  if (HasRealProfiles(profile)) {
    return ListedRealProfile(profile, id) &&
           real_profiles::ClearProfileData(id, std::move(done));
  }
  const std::optional<containers::ContainerId> container =
      ListedProfile(profile, id);
  if (!container) {
    return false;
  }
  containers::ClearUserContainerData(profile, *container, std::move(done));
  return true;
}

bool DeleteSpaceProfile(Profile* profile,
                        const std::string& id,
                        base::OnceClosure done) {
  if (HasRealProfiles(profile)) {
    return ListedRealProfile(profile, id) &&
           DeleteRealSpaceProfile(profile, id, std::move(done));
  }
  const std::optional<containers::ContainerId> container =
      ListedProfile(profile, id);
  if (!container) {
    return false;
  }
  const std::string serialized = containers::Serialize(*container);
  // 1. Its Spaces go back to Default in every window, while they still read
  // it (a Space reads a profile that isn't listed as Default, so whatever
  // still names it afterwards, a reopened window or the stored Spaces, does
  // too). Their empty tabs move into Default now (SetSpaceContainer(), #561);
  // their other tabs close below, not reopen in Default (#744).
  ForEachSpacesWindow(profile, [&](KoanWorkspaceController& spaces) {
    for (const KoanWorkspaceController::SpaceInfo& space : spaces.GetSpaces()) {
      if (space.container == serialized) {
        spaces.SetSpaceContainer(space.id, std::string(),
                                 KoanWorkspaceController::SpaceTabs::kKeep);
      }
    }
  });
  // 2. Out of the list: nothing opens in it any more, and none of its tabs
  // restores into it (SetUserContainerCheck()).
  {
    ScopedListPrefUpdate update(profile->GetPrefs(), prefs::kUserContainers);
    containers::RemoveUserContainer(update.Get(), *container);
  }
  // 3. Its tabs close, without a Recently Closed entry. A Space left with no
  // tab gets its empty tab back, now in the default partition. A page that
  // asks before it is left can keep its tab: its data goes anyway.
  std::vector<tabs::TabHandle> tabs;
  for (content::WebContents* contents :
       containers::GetContainerTabs(profile, *container)) {
    tabs.push_back(tabs::TabInterface::GetFromContents(contents)->GetHandle());
  }
  for (const tabs::TabHandle& handle : tabs) {
    tabs::TabInterface* tab = handle.Get();
    BrowserWindowInterface* browser =
        tab ? tab->GetBrowserWindowInterface() : nullptr;
    if (!browser) {
      continue;
    }
    TabStripModel* tab_strip = browser->GetTabStripModel();
    const int index = tab_strip->GetIndexOfTab(tab);
    if (index != TabStripModel::kNoTab) {
      tab_strip->CloseWebContentsAt(index, TabCloseTypes::CLOSE_NONE);
    }
  }
  // 4. The notifications it shows (a click on one would be dropped anyway,
  // LoadNotificationPartition()).
  CloseSpaceProfileNotifications(profile, *container);
  // 5. Its visits and closed tabs (#474), its data and its folder. What
  // marks them for deletion after a crash goes to disk with the list, before
  // anything is deleted.
  ForgetSpaceProfileHistory(profile, serialized);
  containers::DeleteUserContainerData(profile, *container, std::move(done));
  return true;
}

}  // namespace koan
