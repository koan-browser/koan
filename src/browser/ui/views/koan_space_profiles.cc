// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_space_profiles.h"

#include <algorithm>
#include <memory>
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
#include "base/scoped_observation.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/download/download_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_group_theme.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/webui_url_constants.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/search_engines/choice_made_location.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/sessions/core/tab_restore_service_observer.h"
#include "components/sessions/core/tab_restore_types.h"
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
#include "koan/browser/containers/koan_container_proxy.h"
#include "koan/browser/containers/koan_containers.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_profile_proxy.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_page_notifications.h"
#include "koan/browser/ui/views/koan_pinned_tabs.h"
#include "koan/browser/ui/views/koan_profile_windows.h"
#include "koan/browser/ui/views/koan_session_data.h"
#include "koan/browser/ui/views/koan_space_extensions.h"
#include "koan/browser/ui/views/koan_space_profile_menu.h"
#include "koan/browser/ui/views/koan_space_tunnels.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_tab_auto_closer.h"
#include "koan/browser/ui/views/koan_window_sync.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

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

// The windows of `profile` with Spaces, the window of `first` (a tab's page)
// first.
std::vector<KoanWorkspaceController*> SpacesWindows(
    Profile* profile,
    content::WebContents* first) {
  std::vector<KoanWorkspaceController*> windows;
  ForEachSpacesWindow(profile, [&windows](KoanWorkspaceController& spaces) {
    windows.push_back(&spaces);
  });
  tabs::TabInterface* tab =
      first ? tabs::TabInterface::MaybeGetFromContents(first) : nullptr;
  BrowserWindowInterface* own =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  KoanWorkspaceController* own_spaces =
      own ? KoanWorkspaceController::FromTabStrip(own->GetTabStripModel())
          : nullptr;
  std::ranges::stable_partition(windows,
                                [own_spaces](KoanWorkspaceController* spaces) {
                                  return spaces == own_spaces;
                                });
  return windows;
}

// The proxy of the real profile `info` (#795): its setting, its tunnel's
// state in the host `host`'s tunnels, and whether it is disconnected now.
void FillRealProfileProxy(Profile* host, SpaceProfileInfo& info) {
  const std::optional<containers::ProxySetting> setting =
      real_profiles::ProfileProxy::ProxySettingOf(info.id);
  if (setting && setting->is_ssh()) {
    info.proxy_ssh = setting->ssh;
    const KoanSpaceTunnels* tunnels = KoanSpaceTunnels::Find(host);
    if (const std::optional<KoanSpaceTunnels::Status> status =
            tunnels ? tunnels->StatusFor(info.id) : std::nullopt) {
      info.proxy_state = KoanSpaceTunnels::DescribeState(*status);
    }
  } else if (setting) {
    info.proxy = setting->server;
  }
  // (None before its first network context: then what it would use.)
  const real_profiles::ProfileProxy* proxy = real_profiles::ProfileProxy::Find(
      real_profiles::GetLoadedProfile(info.id));
  const std::optional<containers::RuntimeProxy> now =
      proxy ? proxy->Current()
            : containers::EffectiveProxy(setting, std::nullopt,
                                         /*disconnected_for_run=*/false);
  info.proxy_disconnected = now && !now->connected();
}

std::vector<SpaceProfileInfo> GetRealSpaceProfiles(
    Profile* profile,
    content::WebContents* first) {
  std::vector<SpaceProfileInfo> profiles;
  for (const real_profiles::KoanProfile& listed :
       real_profiles::GetProfiles()) {
    SpaceProfileInfo info;
    info.id = listed.dir;
    info.name = listed.name;
    info.color = static_cast<int>(listed.color);
    info.real = true;
    FillRealProfileProxy(profile, info);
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
  for (KoanWorkspaceController* spaces : SpacesWindows(profile, first)) {
    for (const KoanWorkspaceController::SpaceInfo& space :
         spaces->GetSpaces()) {
      SpaceProfileInfo* info = find(space.profile);
      // (An agent's Space of the profile, #760, is the agent's, for its
      // task: not one the user moves.)
      if (info && !IsAgentSpace(space.id) &&
          !std::ranges::contains(info->spaces, space.name)) {
        info->spaces.push_back(space.name);
        info->space_ids.push_back(space.id.ToString());
      }
    }
  }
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

// The navigations of the closed tabs of the profile `dir` in `service`'s
// list (#752's kTabProfileSessionKey), alone or in a closed window, group or
// split.
std::set<const sessions::SerializedNavigationEntry*> ClosedTabNavigationsOf(
    const sessions::TabRestoreService& service,
    const std::string& dir) {
  std::set<const sessions::SerializedNavigationEntry*> navigations;
  const auto add = [&](const sessions::tab_restore::Tab& tab) {
    const auto stored = tab.extra_data.find(kTabProfileSessionKey);
    if (stored != tab.extra_data.end() && stored->second == dir) {
      for (const sessions::SerializedNavigationEntry& navigation :
           tab.navigations) {
        navigations.insert(&navigation);
      }
    }
  };
  const auto add_all =
      [&](const std::vector<std::unique_ptr<sessions::tab_restore::Tab>>&
              tabs) {
        for (const std::unique_ptr<sessions::tab_restore::Tab>& tab : tabs) {
          add(*tab);
        }
      };
  for (const std::unique_ptr<sessions::tab_restore::Entry>& entry :
       service.entries()) {
    switch (entry->type) {
      case sessions::tab_restore::Type::TAB:
        add(static_cast<const sessions::tab_restore::Tab&>(*entry));
        break;
      case sessions::tab_restore::Type::WINDOW:
        add_all(static_cast<const sessions::tab_restore::Window&>(*entry).tabs);
        break;
      case sessions::tab_restore::Type::GROUP:
        add_all(static_cast<const sessions::tab_restore::Group&>(*entry).tabs);
        break;
      case sessions::tab_restore::Type::SPLIT:
        add_all(static_cast<const sessions::tab_restore::Split&>(*entry).tabs);
        break;
    }
  }
  return navigations;
}

// Takes the closed tabs of a deleted profile `dir` out of the host's
// Recently Closed (#781: they would restore as dropped tabs), once the list
// is loaded (the last session's entries too), then goes. Through
// DeleteNavigationEntries(), which takes a closed tab with all its
// navigations out (out of its window, group or split too) and rewrites the
// list on disk; its predicate sees the entries themselves, so they are
// matched by address.
class ClosedTabsPruner : public sessions::TabRestoreServiceObserver {
 public:
  static void Prune(sessions::TabRestoreService* service, std::string dir) {
    if (!service) {
      return;
    }
    if (service->IsLoaded()) {
      PruneLoaded(*service, dir);
      return;
    }
    // Owns itself until the list is loaded or goes.
    new ClosedTabsPruner(service, std::move(dir));
    service->LoadTabsFromLastSession();
  }

  ClosedTabsPruner(const ClosedTabsPruner&) = delete;
  ClosedTabsPruner& operator=(const ClosedTabsPruner&) = delete;
  ~ClosedTabsPruner() override = default;

  // sessions::TabRestoreServiceObserver:
  void TabRestoreServiceLoaded(sessions::TabRestoreService* service) override {
    observation_.Reset();
    PruneLoaded(*service, dir_);
    delete this;
  }
  void TabRestoreServiceDestroyed(
      sessions::TabRestoreService* service) override {
    observation_.Reset();
    delete this;
  }

 private:
  ClosedTabsPruner(sessions::TabRestoreService* service, std::string dir)
      : dir_(std::move(dir)) {
    observation_.Observe(service);
  }

  static void PruneLoaded(sessions::TabRestoreService& service,
                          const std::string& dir) {
    const std::set<const sessions::SerializedNavigationEntry*> navigations =
        ClosedTabNavigationsOf(service, dir);
    if (navigations.empty()) {
      return;
    }
    service.DeleteNavigationEntries(base::BindRepeating(
        [](const std::set<const sessions::SerializedNavigationEntry*>*
               navigations,
           const sessions::SerializedNavigationEntry& navigation) {
          return navigations->contains(&navigation);
        },
        base::Unretained(&navigations)));
  }

  const std::string dir_;
  base::ScopedObservation<sessions::TabRestoreService,
                          sessions::TabRestoreServiceObserver>
      observation_{this};
};

bool DeleteRealSpaceProfile(Profile* profile,
                            const std::string& dir,
                            base::OnceClosure done) {
  // Arc's rule (#759): not while a Space uses it. Settings moves each first.
  bool used = false;
  ForEachSpacesWindow(profile, [&](KoanWorkspaceController& spaces) {
    for (const KoanWorkspaceController::SpaceInfo& space : spaces.GetSpaces()) {
      used |= space.profile == dir && !IsAgentSpace(space.id);
    }
  });
  if (used) {
    return false;
  }
  // 1. Its tabs left in Koan's windows (Essentials, a tab in another
  // profile's Space, an agent's, window sync's copies) go, without a
  // Recently Closed entry and without asking: the profile is deleted next,
  // and DeleteProfileHelper closes only its own windows
  // (delete_profile_helper.cc), so none of its pages may stay behind.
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
      tab_strip->DetachAndDeleteWebContentsAt(index);
    }
  }
  // 2. Its closed tabs leave Recently Closed (#781).
  ClosedTabsPruner::Prune(TabRestoreServiceFactory::GetForProfile(profile),
                          dir);
  // 3. Out of the list, and Chromium deletes it, folder and all.
  if (!real_profiles::DeleteProfile(dir)) {
    return false;
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(FROM_HERE,
                                                           std::move(done));
  return true;
}

// The Default Space of `window` to show the host's own page in: the active
// one if it is a Default Space, else the first. Nullopt for none.
std::optional<tab_groups::TabGroupId> DefaultSpaceOf(
    KoanWorkspaceController& spaces) {
  std::optional<tab_groups::TabGroupId> found;
  for (const KoanWorkspaceController::SpaceInfo& space : spaces.GetSpaces()) {
    if (!space.profile.empty() || IsAgentSpace(space.id)) {
      continue;
    }
    if (space.active) {
      return space.id;
    }
    if (!found) {
      found = space.id;
    }
  }
  return found;
}

}  // namespace

SpaceProfileInfo::SpaceProfileInfo() = default;
SpaceProfileInfo::SpaceProfileInfo(const SpaceProfileInfo&) = default;
SpaceProfileInfo& SpaceProfileInfo::operator=(const SpaceProfileInfo&) =
    default;
SpaceProfileInfo::~SpaceProfileInfo() = default;

SpaceProfileSettings::SpaceProfileSettings() = default;
SpaceProfileSettings::SpaceProfileSettings(const SpaceProfileSettings&) =
    default;
SpaceProfileSettings& SpaceProfileSettings::operator=(
    const SpaceProfileSettings&) = default;
SpaceProfileSettings::~SpaceProfileSettings() = default;

std::vector<SpaceProfileInfo> GetSpaceProfiles(Profile* profile,
                                               content::WebContents* first) {
  std::vector<SpaceProfileInfo> profiles;
  if (!HasSpaceProfiles(profile)) {
    return profiles;
  }
  if (HasRealProfiles(profile)) {
    return GetRealSpaceProfiles(profile, first);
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

Profile* SpaceProfileOf(Profile* profile, const std::string& id) {
  if (!HasRealProfiles(profile) || profile != real_profiles::GetHostProfile()) {
    return nullptr;
  }
  if (id == kDefaultSpaceProfileId) {
    return profile;
  }
  return ListedRealProfile(profile, id) ? real_profiles::GetLoadedProfile(id)
                                        : nullptr;
}

std::optional<SpaceProfileSettings> GetSpaceProfileSettings(
    Profile* profile,
    const std::string& id) {
  Profile* target = SpaceProfileOf(profile, id);
  if (!target) {
    return std::nullopt;
  }
  SpaceProfileSettings settings;
  if (TemplateURLService* engines =
          TemplateURLServiceFactory::GetForProfile(target)) {
    settings.search_engine_managed = engines->is_default_search_managed();
    const TemplateURL* current = engines->GetDefaultSearchProvider();
    if (current) {
      settings.search_engine = current->sync_guid();
    }
    if (engines->loaded()) {
      for (const TemplateURL* engine : engines->GetTemplateURLs()) {
        if (engine == current || (engines->ShowInDefaultList(engine) &&
                                  engines->CanMakeDefault(engine))) {
          settings.search_engines.push_back(
              {.id = engine->sync_guid(), .name = engine->short_name()});
        }
      }
      // The default first, then Chromium's order.
      std::ranges::stable_partition(
          settings.search_engines,
          [&settings](const SpaceProfileSettings::SearchEngine& engine) {
            return engine.id == settings.search_engine;
          });
    }
  }
  if (DownloadPrefs* downloads = DownloadPrefs::FromBrowserContext(target)) {
    settings.download_folder = downloads->DownloadPath();
    settings.download_folder_managed = downloads->IsDownloadPathManaged();
  }
  return settings;
}

bool SetSpaceProfileSearchEngine(Profile* profile,
                                 const std::string& id,
                                 const std::string& engine) {
  Profile* target = SpaceProfileOf(profile, id);
  TemplateURLService* engines =
      target ? TemplateURLServiceFactory::GetForProfile(target) : nullptr;
  if (!engines || !engines->loaded() || engines->is_default_search_managed()) {
    return false;
  }
  TemplateURL* picked = engines->GetTemplateURLForGUID(engine);
  if (!picked || !engines->CanMakeDefault(picked)) {
    return false;
  }
  engines->SetUserSelectedDefaultSearchProvider(
      picked, search_engines::ChoiceMadeLocation::kSearchSettings);
  return true;
}

bool SetSpaceProfileDownloadFolder(Profile* profile,
                                   const std::string& id,
                                   const base::FilePath& folder) {
  Profile* target = SpaceProfileOf(profile, id);
  DownloadPrefs* downloads =
      target ? DownloadPrefs::FromBrowserContext(target) : nullptr;
  if (!downloads || downloads->IsDownloadPathManaged() || folder.empty()) {
    return false;
  }
  // As Chromium's Settings: Save Page As goes there too.
  downloads->SetDownloadPath(folder);
  return true;
}

GURL SpaceProfilePageURL(SpaceProfilePage page) {
  switch (page) {
    case SpaceProfilePage::kExtensions:
      return GURL(chrome::kChromeUIExtensionsURL);
    case SpaceProfilePage::kPasswords:
      return GURL(chrome::kChromeUIPasswordManagerURL);
    case SpaceProfilePage::kAutofill:
      return GURL(chrome::kChromeUISettingsURL)
          .Resolve(chrome::kAutofillSubPage);
  }
}

content::WebContents* ShowSpaceProfilePage(Profile* profile,
                                           content::WebContents* from,
                                           const std::string& id,
                                           SpaceProfilePage page) {
  Profile* target = SpaceProfileOf(profile, id);
  if (!target) {
    return nullptr;
  }
  const GURL url = SpaceProfilePageURL(page);
  if (target != profile) {
    return OpenTabInProfileSpace(target, url);
  }
  // Default's: in a Default Space of the settings page's window (a new tab
  // is its Space's profile's, #750), or that window's active Space if it
  // has none.
  tabs::TabInterface* tab =
      from ? tabs::TabInterface::MaybeGetFromContents(from) : nullptr;
  BrowserWindowInterface* window =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  if (!window) {
    return OpenTabInProfileSpace(target, url);
  }
  NavigateParams params(window, url, ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  if (KoanWorkspaceController* spaces =
          KoanWorkspaceController::FromTabStrip(window->GetTabStripModel())) {
    if (const std::optional<tab_groups::TabGroupId> space =
            DefaultSpaceOf(*spaces)) {
      spaces->SwitchTo(*space);
      params.group = space;
    }
  }
  Navigate(&params);
  return params.navigated_or_inserted_contents;
}

bool MoveSpaceToProfile(Profile* profile,
                        const std::string& space,
                        const std::string& target) {
  if (!HasRealProfiles(profile) || (target != kDefaultSpaceProfileId &&
                                    !ListedRealProfile(profile, target))) {
    return false;
  }
  const std::string dir =
      target == kDefaultSpaceProfileId ? std::string() : target;
  bool moved = false;
  ForEachSpacesWindow(profile, [&](KoanWorkspaceController& spaces) {
    for (const KoanWorkspaceController::SpaceInfo& info : spaces.GetSpaces()) {
      if (!moved && info.id.ToString() == space && info.profile != dir &&
          !IsAgentSpace(info.id)) {
        spaces.ChangeSpaceProfile(info.id, dir);
        moved = true;
      }
    }
  });
  return moved;
}

bool SetSpaceProfileProxy(Profile* profile,
                          const std::string& id,
                          SpaceProfileProxyKind kind,
                          const std::string& text) {
  const std::optional<std::string> dir = ListedRealProfile(profile, id);
  if (!dir) {
    return false;
  }
  std::optional<containers::ProxySetting> setting;
  switch (kind) {
    case SpaceProfileProxyKind::kDirect:
      break;
    case SpaceProfileProxyKind::kServer: {
      std::optional<std::string> server =
          containers::CanonicalProxyServer(text);
      if (!server) {
        return false;
      }
      setting = containers::ProxySetting{.server = std::move(*server)};
      break;
    }
    case SpaceProfileProxyKind::kSsh: {
      std::optional<std::string> host = containers::CanonicalSshHost(text);
      if (!host) {
        return false;
      }
      setting = containers::ProxySetting{.ssh = std::move(*host)};
      break;
    }
  }
  return real_profiles::ProfileProxy::SetProxySetting(*dir, setting);
}

bool ReconnectSpaceProfileProxy(Profile* profile, const std::string& id) {
  const std::optional<std::string> dir = ListedRealProfile(profile, id);
  KoanSpaceTunnels* tunnels = dir ? KoanSpaceTunnels::Find(profile) : nullptr;
  if (!tunnels || !tunnels->StatusFor(*dir)) {
    return false;
  }
  tunnels->Reconnect(*dir);
  return true;
}

}  // namespace koan
