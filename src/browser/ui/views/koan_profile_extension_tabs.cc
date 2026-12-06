// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_profile_extension_tabs.h"

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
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
#include "chrome/browser/tab_list/tab_list_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/chrome_constants.h"
#include "chrome/common/extensions/api/tabs.h"
#include "components/tabs/public/tab_group.h"
#include "components/tabs/public/tab_interface.h"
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
#include "ui/gfx/range/range.h"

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

// The Spaces whose tabGroups.onCreated waits for the Space's profile, per
// router's profile (RouteGroupChange()).
std::set<std::pair<const void*, tab_groups::TabGroupId>>& PendingCreated() {
  static base::NoDestructor<
      std::set<std::pair<const void*, tab_groups::TabGroupId>>>
      pending;
  return *pending;
}

// Whether `context`'s extensions see `tab` (BuildTabList()'s rule): their
// profile's, not Zen's hidden empty tab.
bool SeesTab(content::BrowserContext* context, tabs::TabInterface* tab) {
  return tab && !IsEmptyTab(tab) &&
         !HidesTabFromExtensionsOf(context, tab->GetContents());
}

// The window indexes of the tabs `context`'s extensions see in `list`,
// `without` left out, of `pinned` state; and how many pinned ones they see
// (also of another state).
struct SeenTabs {
  std::vector<int> same;
  int pinned = 0;
};
SeenTabs SeenTabsOf(content::BrowserContext* context,
                    TabListInterface& list,
                    const tabs::TabInterface* without,
                    bool pinned) {
  SeenTabs seen;
  for (int i = 0; i < list.GetTabCount(); ++i) {
    tabs::TabInterface* tab = list.GetTab(i);
    if (tab == without || !SeesTab(context, tab)) {
      continue;
    }
    if (tab->IsPinned()) {
      ++seen.pinned;
    }
    if (tab->IsPinned() == pinned) {
      seen.same.push_back(i);
    }
  }
  return seen;
}

// For moving `tab` of `list` to the extension's `index`: the window index of
// the tab it goes right before, or right after (`after`), or nullopt when
// the extension sees no other tab of its pinned state.
std::optional<int> MoveAnchor(content::BrowserContext* context,
                              TabListInterface& list,
                              const tabs::TabInterface* tab,
                              int index,
                              bool& after) {
  const SeenTabs seen = SeenTabsOf(context, list, tab, tab->IsPinned());
  if (seen.same.empty()) {
    return std::nullopt;
  }
  const int count = static_cast<int>(seen.same.size());
  // Pinned tabs come first: an unpinned tab's place is after them.
  int place = index < 0 ? count : index - (tab->IsPinned() ? 0 : seen.pinned);
  place = std::clamp(place, 0, count);
  after = place == count;
  return seen.same[after ? count - 1 : place];
}

// The first Space of `contents`' profile in `model`'s window, never an
// agent's (IsAgentSpace(): the agent's tabs only, maybe hidden from the
// extension, #798).
std::optional<tab_groups::TabGroupId> FirstSpaceOfProfile(
    TabStripModel* model,
    content::WebContents* contents) {
  KoanWorkspaceController* spaces =
      KoanWorkspaceController::FromTabStrip(model);
  if (!spaces || !contents) {
    return std::nullopt;
  }
  const std::string profile = real_profiles::DirOf(
      Profile::FromBrowserContext(contents->GetBrowserContext()));
  for (const KoanWorkspaceController::SpaceInfo& space : spaces->GetSpaces()) {
    if (space.profile == profile && !IsAgentSpace(space.id)) {
      return space.id;
    }
  }
  return std::nullopt;
}

// `tab`'s Space when it is one of its profile's, else the first Space of its
// profile in `model`'s window.
std::optional<tab_groups::TabGroupId> OwnSpaceOf(TabStripModel* model,
                                                 tabs::TabInterface* tab) {
  KoanWorkspaceController* spaces =
      KoanWorkspaceController::FromTabStrip(model);
  const std::optional<tab_groups::TabGroupId> group = tab->GetGroup();
  if (spaces && group) {
    const std::optional<KoanWorkspaceController::SpaceInfo> space =
        spaces->GetSpace(*group);
    if (space &&
        space->profile == real_profiles::DirOf(Profile::FromBrowserContext(
                              tab->GetContents()->GetBrowserContext()))) {
      return group;
    }
  }
  return FirstSpaceOfProfile(model, tab->GetContents());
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

bool MapsTabIndexes(content::BrowserContext* context,
                    const extensions::Extension* extension) {
  return extension && context && real_profiles::IsEnabled();
}

int ExtensionTabIndex(content::BrowserContext* context,
                      TabListInterface& list,
                      const tabs::TabInterface* without,
                      int index) {
  if (!context || !real_profiles::IsEnabled() || index < 0) {
    return index;
  }
  // `place` counts the places of `list` without `without`.
  int seen = 0;
  for (int i = 0, place = 0; i < list.GetTabCount() && place < index; ++i) {
    tabs::TabInterface* tab = list.GetTab(i);
    if (tab == without) {
      continue;
    }
    if (SeesTab(context, tab)) {
      ++seen;
    }
    ++place;
  }
  return seen;
}

int ExtensionTabIndexFor(const extensions::Extension* extension,
                         TabListInterface* list,
                         int index) {
  if (!list || !extension || !real_profiles::IsEnabled() || index < 0 ||
      index >= list->GetTabCount()) {
    return index;
  }
  Profile* owner = OwnerOf(*extension);
  return owner ? ExtensionTabIndex(owner, *list, list->GetTab(index), index)
               : index;
}

int ExtensionTabIndexInWindow(content::BrowserContext* context,
                              int window_id,
                              int index) {
  if (!context || !real_profiles::IsEnabled()) {
    return index;
  }
  for (extensions::WindowController* window :
       *extensions::WindowControllerList::GetInstance()) {
    if (window->GetWindowId() != window_id) {
      continue;
    }
    TabListInterface* list =
        window->GetBrowserWindowInterface()
            ? TabListInterface::From(window->GetBrowserWindowInterface())
            : nullptr;
    return list ? ExtensionTabIndex(context, *list, nullptr, index) : index;
  }
  return index;
}

int ModelTabIndex(content::BrowserContext* context,
                  const extensions::Extension* extension,
                  TabListInterface& list,
                  int index) {
  if (!MapsTabIndexes(context, extension) || index < 0) {
    return index;
  }
  int seen = 0;
  for (int i = 0; i < list.GetTabCount(); ++i) {
    if (SeesTab(context, list.GetTab(i)) && seen++ == index) {
      return i;
    }
  }
  return list.GetTabCount();
}

std::optional<int> ToModelTabIndices(content::BrowserContext* context,
                                     const extensions::Extension* extension,
                                     TabListInterface& list,
                                     std::set<int>& indices,
                                     int& active) {
  if (!MapsTabIndexes(context, extension)) {
    return std::nullopt;
  }
  std::set<int> mapped;
  for (int index : indices) {
    const int in_window = ModelTabIndex(context, extension, list, index);
    if (in_window < 0 || in_window >= list.GetTabCount()) {
      return index;
    }
    mapped.insert(in_window);
  }
  // `active` is one of `indices`.
  active = ModelTabIndex(context, extension, list, active);
  indices = std::move(mapped);
  return std::nullopt;
}

int MoveTabForExtension(content::BrowserContext* context,
                        const extensions::Extension* extension,
                        BrowserWindowInterface* window,
                        int tab_index,
                        int index) {
  TabStripModel* model = window ? window->GetTabStripModel() : nullptr;
  TabListInterface* list = window ? TabListInterface::From(window) : nullptr;
  if (!MapsTabIndexes(context, extension) || !model || !list ||
      !model->ContainsIndex(tab_index)) {
    return index;
  }
  tabs::TabInterface* tab = model->GetTabAtIndex(tab_index);
  const bool in_spaces =
      KoanWorkspaceController::FromTabStrip(model) && !tab->IsPinned();
  bool after = false;
  std::optional<int> anchor = MoveAnchor(context, *list, tab, index, after);
  std::optional<tab_groups::TabGroupId> space;
  if (in_spaces) {
    space = anchor ? model->GetTabGroupForTab(*anchor) : std::nullopt;
    // An agent's Space holds its agent's tabs only (IsAgentSpace()): no tab
    // moves into or out of one (an agent's tab the extension sees, with
    // Your extensions on).
    const std::optional<tab_groups::TabGroupId> own = tab->GetGroup();
    if (space && space != own &&
        (IsAgentSpace(*space) || (own && IsAgentSpace(*own)))) {
      space.reset();
    }
    if (!space) {
      // A tab out of every Space (Koan puts it back into one), or kept out
      // of or in an agent's: the end of the tab's Space, or of its
      // profile's first.
      anchor.reset();
      space = OwnSpaceOf(model, tab);
    }
  }
  int to = tab_index;
  if (anchor) {
    // The anchor's index once the tab has left its place.
    const int without = *anchor > tab_index ? *anchor - 1 : *anchor;
    to = after ? without + 1 : without;
  } else if (space) {
    const int end = static_cast<int>(
        model->group_model()->GetTabGroup(*space)->ListTabs().end());
    to = end > tab_index ? end - 1 : end;
  } else {
    return tab_index;
  }
  if (in_spaces && space) {
    model->MoveWebContentsAt(tab_index, to, /*select_after_move=*/false, space);
  } else if (to != tab_index) {
    model->MoveWebContentsAt(tab_index, to, /*select_after_move=*/false);
  }
  return model->GetIndexOfTab(tab);
}

bool PrepareTabMoveToWindow(content::BrowserContext* context,
                            const extensions::Extension* extension,
                            content::WebContents* contents,
                            BrowserWindowInterface* window,
                            int& index,
                            std::string* error) {
  if (!MapsTabIndexes(context, extension) || !window || !contents) {
    return true;
  }
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(contents);
  TabStripModel* model = window->GetTabStripModel();
  if (tab && !tab->IsPinned() && KoanWorkspaceController::FromTabStrip(model) &&
      !FirstSpaceOfProfile(model, contents)) {
    *error = kNoProfileSpaceError;
    return false;
  }
  index = -1;
  return true;
}

Profile* ClosedTabsProfileFor(Profile* profile) {
  if (!IsHosted(profile)) {
    return profile;
  }
  Profile* host = real_profiles::GetHostProfile();
  return host ? host : profile;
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
    // An agent's Space holds only the agent's tabs. Not IsAgentSpace(): an
    // agent's Space is marked only once WriteSpace() is done, and that is
    // when a new Space's held onCreated goes out (RouteGroupChange()).
    const gfx::Range range = groups->GetTabGroup(group)->ListTabs();
    bool agents_only = true;
    for (size_t i = range.start(); i < range.end() && agents_only; ++i) {
      agents_only = containers::HasAgentProcessesWithoutExtensions(
          model->GetWebContentsAt(static_cast<int>(i)));
    }
    if (agents_only) {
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

GroupChangeRoute RouteGroupChange(content::BrowserContext* context,
                                  TabStripModel* model,
                                  const tab_groups::TabGroupId& group,
                                  bool created,
                                  bool closed) {
  if (!real_profiles::IsEnabled() || !context || !model) {
    return GroupChangeRoute::kSend;
  }
  const void* router = ProfileOf(context)->GetOriginalProfile();
  KoanWorkspaceController* spaces =
      KoanWorkspaceController::FromTabStrip(model);
  auto& pending = PendingCreated();
  if (created && spaces && spaces->IsCreatingSpace()) {
    pending.emplace(router, group);
    return GroupChangeRoute::kHide;
  }
  if (pending.contains({router, group})) {
    if (!closed && !(spaces && spaces->IsWritingSpace())) {
      return GroupChangeRoute::kHide;  // Still being made.
    }
    pending.erase({router, group});
    return closed || HidesGroupFromExtensionsOf(context, model, group)
               ? GroupChangeRoute::kHide
               : GroupChangeRoute::kCreatedFirst;
  }
  return HidesGroupFromExtensionsOf(context, model, group)
             ? GroupChangeRoute::kHide
             : GroupChangeRoute::kSend;
}

}  // namespace koan
