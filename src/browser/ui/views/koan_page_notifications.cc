// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_page_notifications.h"

#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/lru_cache.h"
#include "base/functional/bind.h"
#include "base/functional/function_ref.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/notifications/notification_display_service.h"
#include "chrome/browser/notifications/notification_display_service_factory.h"
#include "chrome/browser/notifications/notification_handler.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/prefs/pref_service.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tabs/public/tab_interface.h"
#include "components/url_formatter/elide_url.h"
#include "content/public/browser/notification_event_dispatcher.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/browser/web_contents.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_space_profile_menu.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "ui/base/base_window.h"
#include "ui/message_center/public/cpp/notification.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace koan {

namespace {

// Where a page's notification came from.
struct NotificationSource {
  base::WeakPtr<content::WebContents> contents;
  // The window and Space its tab was in when it showed, for a tab that has
  // closed since.
  base::WeakPtr<BrowserWindowInterface> window;
  std::optional<tab_groups::TabGroupId> space;
  // The page's container, for closing its notifications when its profile is
  // deleted (CloseSpaceProfileNotifications()).
  std::optional<containers::ContainerId> container;
};

// The latest page notifications' sources, by notification id. An entry stays
// after its notification closed until newer ones push it out: macOS keeps
// notifications in its Notification Center, and Koan isn't told of every
// close.
constexpr size_t kMaxNotificationSources = 100;

// What fits in a macOS banner's subtitle (Chromium's
// CreateMacNotificationContext() measures 28 wide characters), which shows a
// set context message untrimmed; past it, the site is cut to its domain so the
// Space's name stays.
constexpr size_t kMaxContextLength = 28;

base::LRUCache<std::string, NotificationSource>& Sources() {
  static base::NoDestructor<base::LRUCache<std::string, NotificationSource>>
      sources(kMaxNotificationSources);
  return *sources;
}

// Whether `contents` is in a Space's profile: a user container, not an agent's
// (whose pages never get the permission) nor the default partition.
bool IsInSpaceProfile(content::WebContents* contents) {
  const std::optional<containers::ContainerId> container =
      containers::ContainerOf(contents);
  return container && container->kind == containers::ContainerKind::kUser;
}

// The window comes forward, out of the Dock or the taskbar if minimised.
void BringToFront(BrowserWindowInterface* window) {
  ui::BaseWindow* base_window = window->GetWindow();
  if (!base_window) {
    return;
  }
  if (base_window->IsMinimized()) {
    base_window->Restore();
  }
  base_window->Activate();
}

// The tab, its Space and its window come forward, as when the user clicks
// the tab in the sidebar.
void ShowTab(content::WebContents* contents) {
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(contents);
  BrowserWindowInterface* window =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  if (!window) {
    return;
  }
  TabStripModel* strip = window->GetTabStripModel();
  if (KoanWorkspaceController* spaces =
          KoanWorkspaceController::FromTabStrip(strip);
      spaces && tab->GetGroup()) {
    spaces->SwitchTo(*tab->GetGroup());
  }
  const int index = strip->GetIndexOfWebContents(contents);
  if (index != TabStripModel::kNoTab) {
    strip->ActivateTabAt(index);
  }
  BringToFront(window);
}

// The Space the closed tab was in comes forward, in its window.
void ShowSpace(BrowserWindowInterface* window,
               const std::optional<tab_groups::TabGroupId>& space) {
  if (KoanWorkspaceController* spaces =
          KoanWorkspaceController::FromTabStrip(window->GetTabStripModel());
      spaces && space) {
    spaces->SwitchTo(*space);
  }
  BringToFront(window);
}

// The line under the title: the site, then `name` (a Space's or a profile's),
// the site cut to its domain if both don't fit.
void SetSpaceContext(message_center::Notification& notification,
                     const std::u16string& name) {
  std::u16string site = url_formatter::FormatOriginForSecurityDisplay(
      url::Origin::Create(notification.origin_url()),
      url_formatter::SchemeDisplay::OMIT_HTTP_AND_HTTPS);
  if (PageNotificationContext(site, name).size() > kMaxContextLength) {
    if (const std::string domain =
            net::registry_controlled_domains::GetDomainAndRegistry(
                notification.origin_url(),
                net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
        !domain.empty()) {
      site = base::UTF8ToUTF16(domain);
    }
  }
  notification.set_context_message(PageNotificationContext(site, name));
}

// The user container a service worker's notification is in (its id names it),
// or nullopt.
std::optional<containers::ContainerId> ContainerOfNotification(
    Profile* profile,
    const std::string& notification_id) {
  const std::string_view domain =
      containers::PartitionDomainOfNotificationId(notification_id);
  if (domain.empty()) {
    return std::nullopt;
  }
  std::optional<containers::ContainerId> container =
      containers::ContainerFromPartitionConfig(
          content::StoragePartitionConfig::Create(profile, domain,
                                                  /*partition_name=*/"",
                                                  /*in_memory=*/false));
  if (!container || container->kind != containers::ContainerKind::kUser) {
    return std::nullopt;
  }
  return container;
}

// A Space of a window and the window.
struct ProfileSpace {
  raw_ptr<BrowserWindowInterface> window = nullptr;
  std::optional<tab_groups::TabGroupId> space;
};

// A Space of a profile, for a site (`origin`) of it: the Space of a tab of
// the site in that profile (`is_tab`), else a window's active Space if it has
// the profile (`is_space`), else the first Space that has it; windows
// (`is_window`, with Spaces) in the order they were last active. No window
// if none has it.
ProfileSpace FindProfileSpace(
    base::FunctionRef<bool(BrowserWindowInterface*)> is_window,
    base::FunctionRef<bool(content::WebContents*)> is_tab,
    base::FunctionRef<bool(const KoanWorkspaceController::SpaceInfo&)> is_space,
    const url::Origin& origin) {
  std::vector<BrowserWindowInterface*> windows;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* window) {
        if (is_window(window) &&
            window->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
            KoanWorkspaceController::FromTabStrip(window->GetTabStripModel())) {
          windows.push_back(window);
        }
        return true;
      });
  for (BrowserWindowInterface* window : windows) {
    TabStripModel* strip = window->GetTabStripModel();
    for (int i = 0; i < strip->count(); ++i) {
      tabs::TabInterface* tab = strip->GetTabAtIndex(i);
      content::WebContents* contents = tab->GetContents();
      if (tab->GetGroup() && is_tab(contents) &&
          url::Origin::Create(contents->GetLastCommittedURL())
              .IsSameOriginWith(origin)) {
        return {window, tab->GetGroup()};
      }
    }
  }
  for (BrowserWindowInterface* window : windows) {
    KoanWorkspaceController* spaces =
        KoanWorkspaceController::FromTabStrip(window->GetTabStripModel());
    if (const std::optional<tab_groups::TabGroupId> active =
            spaces->GetActiveSpace()) {
      if (const std::optional<KoanWorkspaceController::SpaceInfo> space =
              spaces->GetSpace(*active);
          space && is_space(*space)) {
        return {window, active};
      }
    }
  }
  for (BrowserWindowInterface* window : windows) {
    for (const KoanWorkspaceController::SpaceInfo& space :
         KoanWorkspaceController::FromTabStrip(window->GetTabStripModel())
             ->GetSpaces()) {
      if (is_space(space)) {
        return {window, space.id};
      }
    }
  }
  return {};
}

// FindProfileSpace() for a Space's profile that is a user container of
// `profile`, in `profile`'s windows.
ProfileSpace FindContainerSpace(Profile* profile,
                                const containers::ContainerId& container,
                                const url::Origin& origin) {
  const std::string serialized = containers::Serialize(container);
  return FindProfileSpace(
      [&](BrowserWindowInterface* window) {
        return window->GetProfile() == profile;
      },
      [&](content::WebContents* contents) {
        return containers::ContainerOf(contents) == container;
      },
      [&](const KoanWorkspaceController::SpaceInfo& space) {
        return space.container == serialized;
      },
      origin);
}

// Whether `profile` is one of Koan's real profiles (#749): its notifications
// name the Space of its own (#784).
bool IsRealProfile(Profile* profile) {
  return real_profiles::IsEnabled() && profile && !profile->IsOffTheRecord() &&
         !real_profiles::DirOf(profile).empty();
}

// FindProfileSpace() for a real profile, whose tabs are in the host's
// windows.
ProfileSpace FindRealProfileSpace(Profile* profile, const url::Origin& origin) {
  const std::string dir = real_profiles::DirOf(profile);
  return FindProfileSpace(
      [](BrowserWindowInterface* window) { return true; },
      [&](content::WebContents* contents) {
        return Profile::FromBrowserContext(contents->GetBrowserContext()) ==
               profile;
      },
      [&](const KoanWorkspaceController::SpaceInfo& space) {
        return space.profile == dir;
      },
      origin);
}

// The name of `found`'s Space, or empty with none.
std::u16string SpaceNameOf(const ProfileSpace& found) {
  if (!found.window) {
    return std::u16string();
  }
  const std::optional<KoanWorkspaceController::SpaceInfo> space =
      KoanWorkspaceController::FromTabStrip(found.window->GetTabStripModel())
          ->GetSpace(*found.space);
  return space ? space->name : std::u16string();
}

}  // namespace

void OnShowingPageNotification(Profile* profile,
                               message_center::Notification& notification) {
  content::RenderFrameHost* frame =
      content::NotificationEventDispatcher::GetInstance()
          ->GetNonPersistentNotificationFrame(notification.id());
  content::WebContents* contents =
      frame ? content::WebContents::FromRenderFrameHost(frame) : nullptr;
  if (!contents) {
    // A shared worker's notification: no page.
    return;
  }
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(contents);
  BrowserWindowInterface* window =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  KoanWorkspaceController* spaces =
      window ? KoanWorkspaceController::FromTabStrip(window->GetTabStripModel())
             : nullptr;
  Sources().Put(notification.id(),
                NotificationSource{
                    .contents = contents->GetWeakPtr(),
                    .window = window ? window->GetWeakPtr() : nullptr,
                    .space = tab ? tab->GetGroup() : std::nullopt,
                    .container = containers::ContainerOf(contents),
                });

  // A real profile's page (#784), or a page in a Space's container.
  Profile* page_profile =
      Profile::FromBrowserContext(contents->GetBrowserContext());
  const bool real_profile = IsRealProfile(page_profile);
  if (!real_profile && !IsInSpaceProfile(contents)) {
    return;
  }
  // The tab's Space, or for a tab in none (an Essential, a window without
  // Spaces) its profile's name.
  std::u16string name;
  if (spaces && tab->GetGroup()) {
    if (const std::optional<KoanWorkspaceController::SpaceInfo> space =
            spaces->GetSpace(*tab->GetGroup())) {
      name = space->name;
    }
  }
  if (name.empty()) {
    name = real_profile
               ? RealSpaceProfileName(real_profiles::DirOf(page_profile))
               : SpaceProfileName(
                     profile,
                     containers::Serialize(*containers::ContainerOf(contents)));
  }
  SetSpaceContext(notification, name);
}

void OnShowingServiceWorkerNotification(
    Profile* profile,
    message_center::Notification& notification) {
  const url::Origin origin = url::Origin::Create(notification.origin_url());
  // A real profile's (#784): a Space of it, else its name.
  if (IsRealProfile(profile)) {
    std::u16string name = SpaceNameOf(FindRealProfileSpace(profile, origin));
    if (name.empty()) {
      name = RealSpaceProfileName(real_profiles::DirOf(profile));
    }
    SetSpaceContext(notification, name);
    return;
  }
  const std::optional<containers::ContainerId> container =
      ContainerOfNotification(profile, notification.id());
  if (!container) {
    return;
  }
  std::u16string name =
      SpaceNameOf(FindContainerSpace(profile, *container, origin));
  if (name.empty()) {
    name = SpaceProfileName(profile, containers::Serialize(*container));
  }
  SetSpaceContext(notification, name);
}

void LoadNotificationPartition(Profile* profile,
                               const std::string& notification_id) {
  // No notifications off the record; content's lookup is for one on disk.
  if (!profile || profile->IsOffTheRecord()) {
    return;
  }
  const std::optional<containers::ContainerId> container =
      ContainerOfNotification(profile, notification_id);
  if (!container) {
    return;
  }
  for (const containers::UserContainer& listed :
       containers::ParseUserContainers(
           profile->GetPrefs()->GetList(prefs::kUserContainers))) {
    if (listed.id == *container) {
      profile->GetStoragePartition(
          containers::PartitionConfigFor(profile, listed.id),
          /*can_create=*/true);
      return;
    }
  }
}

void PlaceServiceWorkerWindow(content::SiteInstance* worker,
                              NavigateParams& params) {
  Profile* profile = params.initiating_profile;
  if (!worker || !profile || profile->IsOffTheRecord()) {
    return;
  }
  const url::Origin origin =
      params.initiator_origin.value_or(url::Origin::Create(params.url));
  // A real profile's worker has no window of its own: Navigate() opens its
  // tab in a Space of the profile (NavigateInHostWindow(), #751).
  if (IsRealProfile(profile)) {
    return;
  }
  const std::optional<containers::ContainerId> container =
      containers::ContainerFromPartitionConfig(
          worker->GetSecurityPrincipal().GetStoragePartitionConfig());
  if (!container || container->kind != containers::ContainerKind::kUser) {
    return;
  }
  const ProfileSpace found = FindContainerSpace(profile, *container, origin);
  if (found.window) {
    // Its Space's profile (koan::SiteInstanceForNewTab(): a tab no page
    // opened takes its Space's), and a foreground tab shows its Space.
    params.browser = found.window.get();
    params.group = found.space;
    return;
  }
  // No Space has the profile: as a page's tab, the worker's partition.
  params.source_site_instance = worker;
}

void OnPageNotificationClicked(Profile* profile,
                               const std::string& notification_id) {
  base::LRUCache<std::string, NotificationSource>& sources = Sources();
  const auto source = sources.Get(notification_id);
  if (source == sources.end()) {
    return;
  }
  if (content::WebContents* contents = source->second.contents.get()) {
    if (Profile::FromBrowserContext(contents->GetBrowserContext()) == profile) {
      ShowTab(contents);
    }
    return;
  }
  // (A real profile's tab was in a host window, #784.)
  if (BrowserWindowInterface* window = source->second.window.get();
      window && (window->GetProfile() == profile || IsRealProfile(profile))) {
    ShowSpace(window, source->second.space);
  }
}

std::u16string PageNotificationContext(const std::u16string& site,
                                       const std::u16string& space) {
  return space.empty() ? site : base::StrCat({site, u" · ", space});
}

void CloseSpaceProfileNotifications(Profile* profile,
                                    const containers::ContainerId& container) {
  if (!profile || profile->IsOffTheRecord() ||
      container.kind != containers::ContainerKind::kUser) {
    return;
  }
  NotificationDisplayService* display =
      NotificationDisplayServiceFactory::GetForProfile(profile);
  if (!display) {
    return;
  }
  // (Its pages' sources, now: the tabs are about to close.)
  std::set<std::string> pages;
  for (const auto& [id, source] : Sources()) {
    if (source.container == container) {
      pages.insert(id);
    }
  }
  display->GetDisplayed(base::BindOnce(
      [](base::WeakPtr<Profile> profile,
         const containers::ContainerId& container,
         const std::set<std::string>& pages, std::set<std::string> displayed,
         bool supports_synchronization) {
        NotificationDisplayService* display =
            profile ? NotificationDisplayServiceFactory::GetForProfile(
                          profile.get())
                    : nullptr;
        if (!display) {
          return;
        }
        for (const std::string& id : displayed) {
          if (pages.contains(id)) {
            display->Close(NotificationHandler::Type::WEB_NON_PERSISTENT, id);
          } else if (ContainerOfNotification(profile.get(), id) == container) {
            display->Close(NotificationHandler::Type::WEB_PERSISTENT, id);
          }
        }
      },
      profile->GetWeakPtr(), container, std::move(pages)));
}

bool ShowsProfileNotificationNote(content::WebContents* contents) {
  if (!contents || !IsInSpaceProfile(contents)) {
    return false;
  }
  const GURL& url = contents->GetLastCommittedURL();
  if (!url.SchemeIsHTTPOrHTTPS()) {
    return false;
  }
  HostContentSettingsMap* settings =
      HostContentSettingsMapFactory::GetForProfile(
          Profile::FromBrowserContext(contents->GetBrowserContext()));
  return settings && settings->GetContentSetting(
                         url, url, ContentSettingsType::NOTIFICATIONS) !=
                         CONTENT_SETTING_BLOCK;
}

}  // namespace koan
