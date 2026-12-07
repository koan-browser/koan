// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_space_import.h"

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/json/json_writer.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_tabrestore.h"
#include "chrome/browser/ui/browser_window/public/browser_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/serialized_user_agent_override.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tabs/public/tab_group.h"
#include "components/tabs/public/tab_interface.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/importer/koan_imported_spaces.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_essentials_profiles.h"
#include "koan/browser/ui/views/koan_folder_controller.h"
#include "koan/browser/ui/views/koan_folders.h"
#include "koan/browser/ui/views/koan_pinned_tabs.h"
#include "koan/browser/ui/views/koan_session_data.h"
#include "koan/browser/ui/views/koan_space_routes.h"
#include "koan/browser/ui/views/koan_space_theme.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_window_sync_client.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "ui/gfx/range/range.h"

namespace koan {

namespace {

using importer::ImportedItem;
using importer::ImportedRoute;
using importer::ImportedSpace;
using importer::ImportedSpaces;

// The window the import goes into, and its controllers.
struct Window {
  raw_ptr<BrowserWindowInterface> browser;
  raw_ptr<KoanWorkspaceController> spaces;
  raw_ptr<KoanPinnedTabController> pinned;
  // Null where folders are off: their tabs go loose in their Space.
  raw_ptr<KoanFolderController> folders;
  // The profile's: its containers and Space routes.
  raw_ptr<PrefService> prefs;
};

// The profile's most recently active normal window with Spaces, as Zen's
// import takes the most recent browser window with workspaces.
std::optional<Window> FindWindow(Profile* profile) {
  std::optional<Window> found;
  ProfileBrowserCollection::GetForProfile(profile)->ForEach(
      [&](BrowserWindowInterface* browser) {
        BrowserView* browser_view =
            BrowserView::GetBrowserViewForBrowser(browser);
        KoanBrowserViewController* controller =
            browser_view ? KoanBrowserViewController::From(browser_view)
                         : nullptr;
        if (browser->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
            !controller || !controller->workspaces() ||
            !controller->workspaces()->IsEnabled() ||
            !controller->pinned_tabs()) {
          return true;
        }
        KoanFolderController* folders = controller->folders();
        found = Window{
            .browser = browser,
            .spaces = controller->workspaces(),
            .pinned = controller->pinned_tabs(),
            .folders = folders && folders->IsEnabled() ? folders : nullptr,
            .prefs = profile->GetOriginalProfile()->GetPrefs()};
        return false;
      },
      BrowserCollection::Order::kActivation);
  return found;
}

// A theme as Koan stores it (koan_space_theme.h), from Zen's theme object.
std::string StoredTheme(const std::string& zen_theme) {
  const theme::SpaceTheme space_theme =
      theme::SpaceTheme::FromStoredJson(zen_theme);
  return space_theme.is_default()
             ? std::string()
             : base::WriteJson(space_theme.ToDict()).value_or(std::string());
}

// The tabs of `items`, folders' in order (the Essentials have no folders).
void Flatten(const std::vector<ImportedItem>& items,
             std::vector<ImportedItem>& tabs) {
  for (const ImportedItem& item : items) {
    if (item.is_folder) {
      Flatten(item.children, tabs);
    } else {
      tabs.push_back(item);
    }
  }
}

class SpaceImport {
 public:
  // `real_profiles`: ImportSpaces()'s, null with containers.
  SpaceImport(const Window& window, const RealProfileDirs* real_profiles)
      : window_(window), real_profiles_(real_profiles) {}

  size_t Run(const ImportedSpaces& plan) {
    // The Essentials first, each in its profile, while Zen's 12 fit in
    // that profile's grid (container-specific Essentials, #479; with them
    // off, in the one grid); the others are pinned in the first Space. The
    // profiles' Spaces are made after, so a profile's grid isn't the
    // window's yet and its tiles are counted here.
    const bool separate =
        GetEssentialsProfiles(
            BrowserView::GetBrowserViewForBrowser(window_->browser))
            .separate;
    std::map<std::string, int> in_grid;
    std::vector<ImportedItem> essentials;
    Flatten(plan.essentials, essentials);
    std::vector<ImportedItem> leftovers;
    for (const ImportedItem& tab : essentials) {
      const std::string container =
          ContainerFor(tab.profile).value_or(std::string());
      // Its grid (#780): with real profiles `container` is the Koan
      // profile's folder (empty for Default), which keys the grids; else the
      // user container's key.
      const std::string grid =
          !separate ? std::string()
          : real_profiles_
              ? container
              : containers::EssentialsKeyOf(
                    containers::SpaceContainerFromString(container));
      int& used =
          in_grid.try_emplace(grid, window_->pinned->EssentialsCountIn(grid))
              .first->second;
      if (used < KoanPinnedTabController::kMaxEssentials) {
        ++used;
        AddTab(tab, model()->IndexOfFirstNonPinnedTab(), std::nullopt,
               container, {});
      } else {
        leftovers.push_back(tab);
      }
    }
    size_t count = 0;
    // The imported Spaces' names, by their id in the source (for routes).
    std::map<std::string, std::u16string> names;
    for (const ImportedSpace& space : plan.spaces) {
      std::string container;
      const std::optional<tab_groups::TabGroupId> id =
          MakeSpace(space, /*may_take_active=*/count == 0, container);
      if (!id) {
        break;
      }
      if (!space.source_id.empty()) {
        names.emplace(space.source_id, space.name);
      }
      if (count == 0) {
        AddItems(leftovers, *id, container, 0, std::string(), 0);
        leftovers.clear();
      }
      AddItems(space.items, *id, container, 0, std::string(), 0);
      AddOpenTabs(space.tabs, *id, container);
      SelectTab(*id);
      ++count;
    }
    if (const std::optional<tab_groups::TabGroupId> active =
            window_->spaces->GetActiveSpace();
        active && !leftovers.empty()) {
      AddItems(leftovers, *active, OwnTargetOf(*active), 0, std::string(), 0);
    }
    AddRoutes(plan, names);
    return count;
  }

  // `space`'s open tabs (WriteOpenTabs()): one profile's in the window's
  // active Space; each profile's of "All profiles" in the Space of its name
  // and Koan profile `container` (the import's target), else a new one.
  void RunOpenTabs(const ImportedSpace& space, const std::string& container) {
    KoanWorkspaceController* spaces = window_->spaces;
    if (!space.profile) {
      const std::optional<tab_groups::TabGroupId> active =
          spaces->GetActiveSpace();
      if (!active) {
        return;
      }
      // Only Koan's untouched launch Space takes the name the user gave the
      // source profile; never a Space of the user's.
      if (!space.name.empty() && spaces->IsLaunchSpace(*active)) {
        spaces->RenameSpace(*active, space.name);
      }
      const std::string own = OwnTargetOf(*active);
      AddItems(space.items, *active, own, 0, std::string(), 0);
      AddOpenTabs(space.tabs, *active, own);
      SelectTab(*active);
      return;
    }
    // The new Space, if one is made, is in the target's Koan profile too.
    containers_.insert_or_assign(*space.profile, container);
    for (const KoanWorkspaceController::SpaceInfo& info : spaces->GetSpaces()) {
      const std::string& own = real_profiles_ ? info.profile : info.container;
      if (info.name == space.name && own == container) {
        AddItems(space.items, info.id, own, 0, std::string(), 0);
        AddOpenTabs(space.tabs, info.id, own);
        SelectTab(info.id);
        return;
      }
    }
    ImportedSpaces plan;
    plan.spaces.push_back(space);
    Run(plan);
  }

 private:
  TabStripModel* model() const { return window_->browser->GetTabStripModel(); }

  // Whether `space` has pinned tabs or folders (Zen takes the active Space
  // for the first imported one only while it has none).
  bool HasPins(const tab_groups::TabGroupId& space) const {
    const TabGroup* group = model()->group_model()->GetTabGroup(space);
    const gfx::Range range = group->ListTabs();
    for (size_t index = range.start(); index < range.end(); ++index) {
      if (IsPinnedInSpace(model()->GetTabAtIndex(static_cast<int>(index)))) {
        return true;
      }
    }
    return window_->folders && !window_->folders->GetFolders(space).empty();
  }

  // The profile `space`'s tabs are in: its container, or with real
  // profiles its profile's folder.
  std::string OwnTargetOf(const tab_groups::TabGroupId& space) const {
    return real_profiles_ ? window_->spaces->GetSpaceProfile(space)
                          : window_->spaces->GetSpaceContainer(space);
  }

  // The container (Serialize()d, empty for none) of the imported profile
  // `name` (ImportedSpace::profile): the user's container of that name,
  // made the first time (as Zen's containerIdForArcProfile()); nullopt for
  // a source that names none. With real profiles, its Koan profile's
  // folder (`real_profiles_`; empty for Default, and for a name it doesn't
  // list).
  std::optional<std::string> ContainerFor(
      const std::optional<std::u16string>& name) {
    if (!name) {
      return std::nullopt;
    }
    // (With real profiles, the main profile's (empty) name may map to the
    // Koan profile that takes Default's place, #816.)
    if (name->empty() && !real_profiles_) {
      return std::string();
    }
    if (const auto it = containers_.find(*name); it != containers_.end()) {
      return it->second;
    }
    if (real_profiles_) {
      const auto it = real_profiles_->find(
          std::u16string(base::TrimWhitespace(*name, base::TRIM_ALL)));
      return it == real_profiles_->end() ? std::string() : it->second;
    }
    std::optional<containers::ContainerId> id = containers::FindUserContainer(
        window_->prefs->GetList(prefs::kUserContainers), *name);
    if (!id) {
      ScopedListPrefUpdate update(window_->prefs, prefs::kUserContainers);
      if (std::optional<containers::UserContainer> added =
              containers::AddUserContainer(update.Get(), *name)) {
        id = added->id;
      }
    }
    // A name Koan can't take (too long, a control character): the Default.
    std::string container = id ? containers::Serialize(*id) : std::string();
    containers_.emplace(*name, container);
    return container;
  }

  // Makes (or takes) the Space for `space`; `container` is set to the one
  // its tabs open in.
  std::optional<tab_groups::TabGroupId> MakeSpace(const ImportedSpace& space,
                                                  bool may_take_active,
                                                  std::string& container) {
    const std::optional<std::string> imported = ContainerFor(space.profile);
    KoanWorkspaceController::SpaceData data{
        .name = space.name,
        .icon = space.icon,
        .theme = {.stored = StoredTheme(space.theme)}};
    // The Space's own: its container, or with real profiles its profile.
    std::string& target = real_profiles_ ? data.profile : data.container;
    target = imported.value_or(std::string());
    KoanWorkspaceController* spaces = window_->spaces;
    if (const std::optional<tab_groups::TabGroupId> active =
            spaces->GetActiveSpace();
        may_take_active && active && !HasPins(*active)) {
      const std::string own = OwnTargetOf(*active);
      // It takes the imported Space's profile; without one (Zen), it keeps
      // its own. Its empty tab follows (MatchEmptyTabsToSpaceContainers()).
      if (!imported) {
        target = own;
      }
      // A profile the user gave the Space stays: the imported Space of
      // another profile is made new (Zen never takes the active Space for
      // a container Space).
      if (own.empty() || own == target) {
        container = target;
        spaces->WriteSpace(*active, data);
        if (real_profiles_ && own != target) {
          // Its empty tab reopens in the profile (#756).
          spaces->SetSpaceProfile(*active, target);
        }
        spaces->ApplySpaceColor();
        return active;
      }
    }
    container = target;
    // At the end of the Spaces, with an empty tab, as Zen's new Space.
    tabs::TabInterface* tab =
        EnsureEmptyTab(window_->browser, std::nullopt, model()->count(),
                       /*foreground=*/false);
    if (!tab) {
      return std::nullopt;
    }
    return spaces->CreateBackgroundSpace(model()->GetIndexOfTab(tab), data);
  }

  // The session data key a restored tab finds its profile under: its
  // container's (containers::SiteInstanceForRestoredTab()), or its real
  // profile's (ProfileOfRestoredTab()).
  const char* ProfileSessionKey() const {
    return real_profiles_ ? kTabProfileSessionKey
                          : containers::kContainerSessionKey;
  }

  // Adds `items` to `space` (its tabs in `container`), in folder `folder`
  // (0: none, `token` empty).
  void AddItems(const std::vector<ImportedItem>& items,
                const tab_groups::TabGroupId& space,
                const std::string& container,
                int folder,
                const std::string& token,
                int depth) {
    for (const ImportedItem& item : items) {
      if (!item.is_folder) {
        std::map<std::string, std::string> data;
        if (!token.empty()) {
          // It joins its folder as it is added (koan_folders.h).
          data[kFolderSessionKey] = token;
        }
        const TabGroup* group = model()->group_model()->GetTabGroup(space);
        // An Essential that didn't fit keeps its own profile.
        Remember(item, space,
                 AddTab(item,
                        static_cast<int>(group->ListTabs().start()) +
                            added_[space]++,
                        space, ContainerFor(item.profile).value_or(container),
                        std::move(data)));
        continue;
      }
      // Without folders, or deeper than Koan's, a folder's tabs go where it
      // would be (as Zen's import flattens past its depth).
      if (!window_->folders || depth >= KoanFolderController::kMaxDepth) {
        AddItems(item.children, space, container, folder, token, depth);
        continue;
      }
      std::string child_token =
          base::Uuid::GenerateRandomV4().AsLowercaseString();
      const int child = window_->folders->AddSyncedFolder(
          child_token, item.title.empty() ? u"Folder" : item.title,
          item.collapsed, folder, space);
      AddItems(item.children, space, container, child, child_token, depth + 1);
    }
  }

  // Adds `tabs` (another browser's open tabs, #646) to `space` (in
  // `container`), unpinned, after its pinned tabs.
  void AddOpenTabs(const std::vector<ImportedItem>& tabs,
                   const tab_groups::TabGroupId& space,
                   const std::string& container) {
    for (const ImportedItem& item : tabs) {
      const TabGroup* group = model()->group_model()->GetTabGroup(space);
      std::map<std::string, std::string> data;
      if (!container.empty()) {
        data[ProfileSessionKey()] = container;
      }
      Remember(item, space,
               AddRestoredTab(item,
                              static_cast<int>(group->ListTabs().start()) +
                                  added_[space]++,
                              space, /*pin=*/false, data));
    }
  }

  // Remembers `tab` as the one `space` shows if `item` was its window's
  // selected tab (#646).
  void Remember(const ImportedItem& item,
                const tab_groups::TabGroupId& space,
                tabs::TabInterface* tab) {
    if (item.selected && tab) {
      selected_[space] = tab->GetHandle();
    }
  }

  // Shows the tab `space`'s source window had selected (#646): selected
  // now if `space` is the window's active Space, else when the user
  // switches to it.
  void SelectTab(const tab_groups::TabGroupId& space) {
    const auto it = selected_.find(space);
    tabs::TabInterface* tab =
        it == selected_.end() ? nullptr : it->second.Get();
    if (!tab) {
      return;
    }
    if (window_->spaces->GetActiveSpace() == space) {
      model()->ActivateTabAt(model()->GetIndexOfTab(tab));
    } else {
      window_->spaces->SetLastActiveTab(space, tab);
    }
  }

  // An unloaded tab at `index`, in `space` (pinned to it) or else an
  // Essential, at its pinned URL with its title and label; in `container`
  // (Serialize()d, empty for none) once it loads, as a restored tab
  // (containers::SiteInstanceForRestoredTab()).
  tabs::TabInterface* AddTab(const ImportedItem& item,
                             int index,
                             const std::optional<tab_groups::TabGroupId>& space,
                             const std::string& container,
                             std::map<std::string, std::string> data) {
    if (!container.empty()) {
      data[ProfileSessionKey()] = container;
    }
    KoanTabState state;
    state.pinned_url = item.url;
    state.pinned_in_space = space.has_value();
    state.custom_title = item.label;
    data[kPinnedTabSessionKey] = state.Serialize();
    return AddRestoredTab(item, index, space, /*pin=*/!space, data);
  }

  // An unloaded tab at `index` with `item`'s back/forward history (another
  // browser's open tab, #646), else its URL and title alone.
  tabs::TabInterface* AddRestoredTab(
      const ImportedItem& item,
      int index,
      const std::optional<tab_groups::TabGroupId>& space,
      bool pin,
      const std::map<std::string, std::string>& data) {
    std::vector<sessions::SerializedNavigationEntry> navigations =
        item.navigations;
    int selected_navigation = item.current_navigation;
    if (navigations.empty()) {
      sessions::SerializedNavigationEntry& navigation =
          navigations.emplace_back();
      navigation.set_index(0);
      navigation.set_virtual_url(item.url);
      navigation.set_title(item.title);
      navigation.set_timestamp(base::Time::Now());
      selected_navigation = 0;
    }
    content::WebContents* contents = chrome::AddRestoredTab(
        window_->browser, navigations, index, selected_navigation,
        /*extension_app_id=*/std::string(), space,
        /*select=*/false, pin, base::TimeTicks(), base::Time(),
        /*storage_namespace=*/nullptr, sessions::SerializedUserAgentOverride(),
        data, /*from_session_restore=*/true,
        /*is_active_browser=*/std::nullopt);
    return contents ? tabs::TabInterface::MaybeGetFromContents(contents)
                    : nullptr;
  }

  // The source's link rules as Space routes (prefs::kSpaceRoutes) to the
  // Spaces made, by name (`names`, by source id), after the user's own and
  // without repeating one; its default for links from other apps only
  // while the user has none.
  void AddRoutes(const ImportedSpaces& plan,
                 const std::map<std::string, std::u16string>& names) {
    std::vector<SpaceRoute> routes =
        ParseSpaceRoutes(window_->prefs->GetList(prefs::kSpaceRoutes));
    bool changed = false;
    for (const ImportedRoute& imported : plan.routes) {
      const auto name = names.find(imported.space_id);
      if (name == names.end()) {
        continue;
      }
      SpaceRoute route{.reference = imported.reference,
                       .match = imported.match == ImportedRoute::Match::kEqualTo
                                    ? SpaceRouteMatch::kEqualTo
                                    : SpaceRouteMatch::kContains,
                       .space = name->second};
      if (!std::ranges::contains(routes, route)) {
        routes.push_back(std::move(route));
        changed = true;
      }
    }
    if (changed) {
      window_->prefs->SetList(prefs::kSpaceRoutes, SpaceRoutesToValue(routes));
    }
    if (plan.external_default &&
        window_->prefs->GetString(prefs::kSpaceRoutingExternalDefault)
            .empty()) {
      if (const auto name = names.find(*plan.external_default);
          name != names.end()) {
        window_->prefs->SetString(prefs::kSpaceRoutingExternalDefault,
                                  base::UTF16ToUTF8(name->second));
      }
    }
  }

  const raw_ref<const Window> window_;
  const raw_ptr<const RealProfileDirs> real_profiles_;
  // The tabs added to each Space so far, after which the next one goes.
  std::map<tab_groups::TabGroupId, int> added_;
  // The tab each Space shows (#646).
  std::map<tab_groups::TabGroupId, tabs::TabHandle> selected_;
  // The containers of the imported profiles so far, by name.
  std::map<std::u16string, std::string> containers_;
};

}  // namespace

size_t ImportSpaces(Profile* profile,
                    const ImportedSpaces& plan,
                    const RealProfileDirs* real_profiles) {
  if (plan.empty()) {
    return 0;
  }
  const std::optional<Window> window = FindWindow(profile);
  if (!window) {
    LOG(WARNING) << "Koan import: no window with Spaces to import them into";
    return 0;
  }
  return SpaceImport(*window, real_profiles).Run(plan);
}

bool WriteOpenTabs(Profile* target,
                   const ImportedSpace& space,
                   const std::string& container,
                   const RealProfileDirs* real_profiles) {
  const std::optional<Window> window = FindWindow(target);
  if (!window) {
    LOG(WARNING) << "Koan import: no window with Spaces for the open tabs";
    return false;
  }
  SpaceImport(*window, real_profiles).RunOpenTabs(space, container);
  return true;
}

std::map<std::string, std::vector<std::string>> SpaceIdsByProfile(
    Profile* profile) {
  std::map<std::string, std::vector<std::string>> ids;
  const std::optional<Window> window = FindWindow(profile);
  BrowserView* browser_view =
      window ? BrowserView::GetBrowserViewForBrowser(window->browser) : nullptr;
  KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  KoanWindowSyncClient* client =
      controller ? controller->window_sync() : nullptr;
  if (!client) {
    return ids;
  }
  for (const KoanWorkspaceController::SpaceInfo& space :
       window->spaces->GetSpaces()) {
    if (std::string id = client->GetSpaceSyncId(space.id); !id.empty()) {
      ids[space.container].push_back(std::move(id));
    }
  }
  return ids;
}

}  // namespace koan
