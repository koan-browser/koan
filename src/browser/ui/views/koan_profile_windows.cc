// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_profile_windows.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/auto_reset.h"
#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/memory/raw_ref.h"
#include "base/no_destructor.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/tab_contents/tab_util.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/navigator/browser_navigator_params_utils.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/window_feature_controller/window_feature_controller.h"
#include "chrome/common/chrome_constants.h"
#include "chrome/common/chrome_switches.h"
#include "components/prefs/pref_service.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tabs/public/tab_group.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/child_process_host.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"
#include "koan/browser/profiles/koan_profile_list.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_session_data.h"
#include "koan/browser/ui/views/koan_space_containers.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_window_sync_hooks.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/browser/ui/webui/koan_settings_url.h"
#include "ui/base/base_window.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace koan {

namespace {

// A Koan profile: listed, with the flag on. Not its private profile, nor the
// host.
bool IsHosted(const Profile* profile) {
  return profile && real_profiles::IsEnabled() && !profile->IsOffTheRecord() &&
         !real_profiles::DirOf(profile).empty();
}

// The host: Default, the profile every Koan window is (#749).
Profile* HostProfile() {
  ProfileManager* manager = g_browser_process->profile_manager();
  return manager ? manager->GetProfileByPath(
                       manager->user_data_dir().Append(chrome::kInitialProfile))
                 : nullptr;
}

// The Koan window a lookup for a Koan profile gave this task, and whose new
// tabs, until the task ends, are that profile's: the window a caller of
// FindHostWindowForProfile() or Browser::Create() opens its tabs in.
struct HostedWindow {
  base::WeakPtr<BrowserWindowInterface> window;
  base::FilePath profile;
};

std::vector<HostedWindow>& HostedWindows() {
  static base::NoDestructor<std::vector<HostedWindow>> windows;
  return *windows;
}

Profile* HostedProfileOf(BrowserWindowInterface* window) {
  ProfileManager* manager = g_browser_process->profile_manager();
  for (const HostedWindow& hosted : HostedWindows()) {
    if (manager && hosted.window.get() == window) {
      Profile* profile = manager->GetProfileByPath(hosted.profile);
      return IsHosted(profile) ? profile : nullptr;
    }
  }
  return nullptr;
}

// The Koan profile a launch with --profile-directory opens its tabs in, while
// it does (WillOpenStartupTabs()).
base::FilePath& StartupProfilePath() {
  static base::NoDestructor<base::FilePath> path;
  return *path;
}

// Set while NavigateInHostWindow() runs its own Navigate().
bool g_navigating = false;

// Set while OpenTabInProfileSpace() opens a page that must be its profile's,
// whatever it is: a profile's own Addresses and cards (chrome://settings/
// autofill) from Settings > Profiles (#759).
bool g_in_named_profile = false;

// The Koan profile of a launch with --profile-directory, for a tab it opens
// in `window`, a Koan window.
Profile* StartupProfile(BrowserWindowInterface* window) {
  if (StartupProfilePath().empty() ||
      window->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      window->GetProfile() != HostProfile()) {
    return nullptr;
  }
  Profile* profile = g_browser_process->profile_manager()->GetProfileByPath(
      StartupProfilePath());
  return IsHosted(profile) ? profile : nullptr;
}

KoanWorkspaceController* SpacesOf(BrowserWindowInterface* window) {
  BrowserView* view =
      window ? BrowserView::GetBrowserViewForBrowser(window) : nullptr;
  KoanBrowserViewController* controller =
      view ? KoanBrowserViewController::From(view) : nullptr;
  KoanWorkspaceController* spaces =
      controller ? controller->workspaces() : nullptr;
  return spaces && spaces->IsEnabled() ? spaces : nullptr;
}

// The Space of `dir` (a Koan profile's folder) the window opens its tabs in:
// the active Space if it uses the profile, else the first one that does.
std::optional<tab_groups::TabGroupId> ProfileSpace(
    const KoanWorkspaceController& spaces,
    const std::string& dir) {
  const std::vector<KoanWorkspaceController::SpaceInfo> all =
      spaces.GetSpaces();
  // Never an agent's Space of the profile (#760): the user's tabs aren't
  // the agent's.
  for (const KoanWorkspaceController::SpaceInfo& space : all) {
    if (space.active && space.profile == dir && !IsAgentSpace(space.id)) {
      return space.id;
    }
  }
  for (const KoanWorkspaceController::SpaceInfo& space : all) {
    if (space.profile == dir && !IsAgentSpace(space.id)) {
      return space.id;
    }
  }
  return std::nullopt;
}

std::u16string ProfileName(const std::string& dir) {
  const std::optional<real_profiles::KoanProfile> listed =
      real_profiles::FindProfile(dir);
  return listed ? base::UTF8ToUTF16(listed->name) : std::u16string();
}

// Puts `tab` (a tab of the Koan profile `dir`) into a Space of its profile
// in its window: the one the window has (ProfileSpace()), else a new Space
// named after the profile (shown only for a foreground tab).
void PlaceTab(tabs::TabInterface* tab, const std::string& dir, bool show) {
  BrowserWindowInterface* window = tab->GetBrowserWindowInterface();
  KoanWorkspaceController* spaces = SpacesOf(window);
  if (!spaces || tab->IsPinned()) {
    return;
  }
  TabStripModel* model = window->GetTabStripModel();
  const std::optional<tab_groups::TabGroupId> current = tab->GetGroup();
  if (current) {
    const std::optional<KoanWorkspaceController::SpaceInfo> info =
        spaces->GetSpace(*current);
    if (info && info->profile == dir) {
      return;
    }
  }
  const int index = model->GetIndexOfTab(tab);
  if (index == TabStripModel::kNoTab) {
    return;
  }
  if (const std::optional<tab_groups::TabGroupId> space =
          ProfileSpace(*spaces, dir)) {
    model->AddToExistingGroup({index}, *space, /*add_to_end=*/true);
    if (show) {
      spaces->SwitchTo(*space);
      model->ActivateTab(tab);
    }
    return;
  }
  // A new Space: never the window's own Space given the profile, which in a
  // synced window is every window's (the user's Default Space).
  const std::u16string name = ProfileName(dir);
  if (show) {
    spaces->CreateSpaceFromTabs({index}, {.name = name, .profile = dir});
    return;
  }
  // A background tab: its Space is made without showing it.
  if (current) {
    model->RemoveFromGroup({index});
  }
  spaces->CreateBackgroundSpace(model->GetIndexOfTab(tab),
                                {.name = name, .profile = dir});
}

// PlaceTab(), after the window has set up its Spaces: a window that has just
// opened makes them in its first update, which is posted as its first tab
// is added, and a synced one takes the other windows' Spaces once it joins
// window sync, a little later. `hops` tasks later, then again a few times
// while the tab is not in a Space of its profile. By the tab once it is in
// a window: a window's first empty page becomes its Space's empty tab,
// whose page is the host's (#750's MatchEmptyTabsToSpaceContainers()), and
// the tab's Space still takes the profile.
// The tab PlaceTabSoon() was to place became `window`'s Space's empty tab, a
// new tab of the host's (#750's MatchEmptyTabsToSpaceContainers()): the
// window shows a Space of the profile, a new one from that empty tab if it
// has none.
void ShowProfileSpace(BrowserWindowInterface* window, const std::string& dir) {
  KoanWorkspaceController* spaces = SpacesOf(window);
  if (!spaces) {
    return;
  }
  if (const std::optional<tab_groups::TabGroupId> space =
          ProfileSpace(*spaces, dir)) {
    spaces->SwitchTo(*space);
    return;
  }
  TabStripModel* model = window->GetTabStripModel();
  tabs::TabInterface* active = model->GetActiveTab();
  // (Only the empty tab: a page the user has there stays in its Space.)
  if (active && !active->IsPinned() && IsEmptyTab(active)) {
    spaces->CreateSpaceFromTabs({model->GetIndexOfTab(active)},
                                {.name = ProfileName(dir), .profile = dir});
  }
}

void PlaceTabSoon(base::WeakPtr<content::WebContents> contents,
                  tabs::TabHandle handle,
                  const std::string& dir,
                  bool show,
                  int hops,
                  int checks = 5,
                  base::WeakPtr<BrowserWindowInterface> window = nullptr) {
  // Until it is placed, #756's repair (MatchTabsToSpaceProfiles()) leaves it
  // in whatever Space it is in now.
  SetAwaitingSpace(contents.get(), true);
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<content::WebContents> contents,
             tabs::TabHandle handle, const std::string& dir, bool show,
             int hops, int checks,
             base::WeakPtr<BrowserWindowInterface> window) {
            tabs::TabInterface* tab = handle.Get();
            if (!tab && contents) {
              tab = tabs::TabInterface::MaybeGetFromContents(contents.get());
            }
            if (tab) {
              window = tab->GetBrowserWindowInterface()->GetWeakPtr();
            }
            if (hops > 1) {
              PlaceTabSoon(contents, tab ? tab->GetHandle() : handle, dir, show,
                           hops - 1, checks, window);
              return;
            }
            // Placed now, or not at all: the repair may look at it again.
            SetAwaitingSpace(contents.get(), false);
            if (!tab) {
              if (window && show) {
                ShowProfileSpace(window.get(), dir);
              }
              return;
            }
            PlaceTab(tab, dir, show);
            KoanWorkspaceController* spaces =
                SpacesOf(tab->GetBrowserWindowInterface());
            const std::optional<KoanWorkspaceController::SpaceInfo> space =
                spaces && tab->GetGroup() ? spaces->GetSpace(*tab->GetGroup())
                                          : std::nullopt;
            if (spaces && (!space || space->profile != dir) && checks > 1) {
              PlaceTabSoon(contents, tab->GetHandle(), dir, show, 1, checks - 1,
                           window);
            }
          },
          contents, handle, dir, show, hops, checks, window),
      checks < 5 ? base::Milliseconds(200) : base::TimeDelta());
}

BrowserWindowInterface* LastHostWindow(Profile* host) {
  return ProfileBrowserCollection::GetForProfile(host)->FindTabbedBrowser();
}

BrowserWindowInterface* NewHostWindow(Profile* host, bool user_gesture) {
  if (GetBrowserWindowCreationStatusForProfile(*host) !=
      BrowserWindowInterface::CreationStatus::kOk) {
    return nullptr;
  }
  // As upstream's window for a link (Zen's New Blank Window rule).
  base::ScopedClosureRunner blank = WillOpenWindowForNavigation(host);
  BrowserWindowCreateParams create_params(*host, user_gesture);
  // The window is for the tab: no session of the host's comes back with it.
  create_params.should_trigger_session_restore = false;
  return CreateBrowserWindow(std::move(create_params));
}

bool OpensTab(WindowOpenDisposition disposition) {
  switch (disposition) {
    case WindowOpenDisposition::kCurrentTab:
    case WindowOpenDisposition::kSingletonTab:
    case WindowOpenDisposition::kSwitchToTab:
    case WindowOpenDisposition::kNewForegroundTab:
    case WindowOpenDisposition::kNewBackgroundTab:
    case WindowOpenDisposition::kNewSplitView:
    case WindowOpenDisposition::kNewWindow:
      return true;
    default:
      return false;
  }
}

// The profile of the page that started the navigation, if one did.
Profile* SourceProfile(const NavigateParams& params) {
  if (params.source_site_instance) {
    return Profile::FromBrowserContext(
        params.source_site_instance->GetBrowserContext());
  }
  if (params.source_contents) {
    return Profile::FromBrowserContext(
        params.source_contents->GetBrowserContext());
  }
  return nullptr;
}

// Whether a URL is the singleton tab's: as upstream's matching
// (GetIndexOfExistingTabMatchingURL()), without the ref, and for
// IGNORE_AND_NAVIGATE without the path and query too.
bool MatchesSingleton(const GURL& tab_url, const NavigateParams& params) {
  GURL::Replacements replacements;
  replacements.ClearRef();
  if (params.path_behavior == NavigateParams::IGNORE_AND_NAVIGATE) {
    replacements.ClearPath();
    replacements.ClearQuery();
  }
  return tab_url.ReplaceComponents(replacements) ==
         params.url.ReplaceComponents(replacements);
}

tabs::TabInterface* FindProfileTab(BrowserWindowInterface* window,
                                   Profile* profile,
                                   const NavigateParams& params) {
  for (tabs::TabInterface* tab : *window->GetTabStripModel()) {
    content::WebContents* contents = tab->GetContents();
    if (contents->GetBrowserContext() == profile &&
        MatchesSingleton(contents->GetURL(), params)) {
      return tab;
    }
  }
  return nullptr;
}

// Upstream drops what ties a new tab to a page of another profile (a link
// from a different profile, NavigateImpl()); so does this, for the page's
// frame and process too, which LoadURLWithParams() would look up in the
// tab's profile.
void ForgetSourceOfOtherProfile(NavigateParams* params, Profile* profile) {
  Profile* source = SourceProfile(*params);
  if (!source || source == profile) {
    return;
  }
  params->opener = nullptr;
  params->source_contents = nullptr;
  params->source_site_instance = nullptr;
  params->referrer = content::Referrer();
  params->initiator_frame_token.reset();
  params->initiator_process_id = content::ChildProcessHost::kInvalidUniqueID;
  params->initiator_navigation_state = nullptr;
  params->blob_url_loader_factory = nullptr;
  params->is_renderer_initiated = false;
}

}  // namespace

content::WebContents* OpenTabInProfileSpace(Profile* profile,
                                            const GURL& url,
                                            ui::PageTransition transition,
                                            bool foreground,
                                            bool new_window) {
  NavigateParams params(profile, url, transition);
  params.disposition = new_window   ? WindowOpenDisposition::kNewWindow
                       : foreground ? WindowOpenDisposition::kNewForegroundTab
                                    : WindowOpenDisposition::kNewBackgroundTab;
  params.window_action = foreground ? NavigateParams::WindowAction::kShowWindow
                                    : NavigateParams::WindowAction::kNoAction;
  if (!IsHosted(profile)) {
    // The host's own tab: its Space is a Space of Default.
    Navigate(&params);
    return params.navigated_or_inserted_contents;
  }
  base::AutoReset<bool> named(&g_in_named_profile, true);
  NavigateInHostWindow(&params);
  return params.navigated_or_inserted_contents;
}

std::optional<base::WeakPtr<content::NavigationHandle>> NavigateInHostWindow(
    NavigateParams* params) {
  if (g_navigating || !real_profiles::IsEnabled() ||
      !OpensTab(params->disposition)) {
    return std::nullopt;
  }
  const bool new_window =
      params->disposition == WindowOpenDisposition::kNewWindow;
  BrowserWindowInterface* const browser = params->browser;
  Profile* profile = nullptr;
  // The Koan window the tab opens in; null: the last active one.
  BrowserWindowInterface* window = nullptr;
  if (!browser) {
    profile = params->initiating_profile;
    if (!IsHosted(profile)) {
      return std::nullopt;
    }
  } else if (Profile* hosted = HostedProfileOf(browser)) {
    // A Koan window a lookup for the profile gave (FindHostWindowForProfile(),
    // Browser::Create()). A page's own navigation in its tab stays its own.
    if (params->disposition == WindowOpenDisposition::kCurrentTab &&
        params->source_contents) {
      return std::nullopt;
    }
    profile = hosted;
    window = browser;
  } else if (Profile* starting = StartupProfile(browser)) {
    // The launch's tabs, with --profile-directory of the profile. A page's own
    // navigation in its tab stays its own.
    if (params->disposition == WindowOpenDisposition::kCurrentTab &&
        params->source_contents) {
      return std::nullopt;
    }
    profile = starting;
    window = browser;
  } else if (IsHosted(browser->GetProfile())) {
    // One of the profile's popup or app windows: a tab it can't hold.
    const WindowFeatureController* features =
        WindowFeatureController::From(browser);
    if (params->disposition == WindowOpenDisposition::kCurrentTab ||
        (!new_window && features &&
         features->CanSupportWindowFeature(
             WindowFeatureController::WindowFeature::kFeatureTabStrip))) {
      return std::nullopt;
    }
    profile = browser->GetProfile();
  } else if (new_window &&
             browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
             IsHosted(SourceProfile(*params))) {
    // Open Link in New Window (or Shift+click) on a tab of the profile.
    profile = SourceProfile(*params);
  } else {
    return std::nullopt;
  }
  Profile* const host = HostProfile();
  if (!host || host == profile) {
    return std::nullopt;
  }
  // The tab's own profile: the profile's, but chrome://settings opens in the
  // host whatever Space it is in, as a Space's tab of it does (#750,
  // koan_space_containers.h), unless OpenTabInProfileSpace() asks for the
  // profile's own (#759: its Koan sections read the host's settings either
  // way).
  Profile* const tab_profile =
      settings::IsSettingsURL(params->url) && !g_in_named_profile ? host
                                                                  : profile;
  // A page to put in, which must be the profile's.
  if (params->contents_to_insert &&
      params->contents_to_insert->GetBrowserContext() != profile) {
    return std::nullopt;
  }
  const std::string dir = real_profiles::DirOf(profile);
  const bool foreground =
      params->disposition != WindowOpenDisposition::kNewBackgroundTab;

  bool fresh = false;
  if (new_window) {
    window = nullptr;
  } else if (!window) {
    window = LastHostWindow(host);
  }
  if (!window) {
    window = NewHostWindow(host, params->user_gesture);
    fresh = true;
  }
  if (!window) {
    // No window of the profile's either.
    params->browser = nullptr;
    return base::WeakPtr<content::NavigationHandle>();
  }

  ForgetSourceOfOtherProfile(params, tab_profile);

  // Singleton tabs (Settings, Downloads, ...): the profile's own, if open.
  if (!fresh && !params->contents_to_insert &&
      (params->disposition == WindowOpenDisposition::kSingletonTab ||
       params->disposition == WindowOpenDisposition::kSwitchToTab)) {
    if (tabs::TabInterface* tab =
            FindProfileTab(window, tab_profile, *params)) {
      if (KoanWorkspaceController* spaces = SpacesOf(window);
          spaces && tab->GetGroup()) {
        spaces->SwitchTo(*tab->GetGroup());
      }
      window->GetTabStripModel()->ActivateTab(tab);
      content::WebContents* contents = tab->GetContents();
      base::WeakPtr<content::NavigationHandle> handle;
      if (params->path_behavior == NavigateParams::IGNORE_AND_NAVIGATE &&
          contents->GetURL() != params->url) {
        handle = contents->GetController().LoadURLWithParams(
            LoadURLParamsFromNavigateParams(contents, params));
      }
      if (params->window_action != NavigateParams::WindowAction::kNoAction) {
        window->GetWindow()->Show();
      }
      params->browser = window;
      params->navigated_or_inserted_contents = contents;
      return handle;
    }
  }

  // The page, made in the profile (CreateTargetContents() makes it in the
  // window's) and loaded once it is in the window.
  std::unique_ptr<content::WebContents> owned =
      std::move(params->contents_to_insert);
  std::optional<content::NavigationController::LoadURLParams> load;
  if (!owned) {
    content::WebContents::CreateParams create_params(
        tab_profile,
        tab_util::GetSiteInstanceForNewTab(tab_profile, params->url));
    create_params.initially_hidden = !foreground;
    owned = content::WebContents::Create(create_params);
    if (!params->url.is_empty()) {
      load.emplace(LoadURLParamsFromNavigateParams(owned.get(), params));
    }
  }
  content::WebContents* const contents = owned.get();

  // Its Space, when the window has one for it already; else it gets one
  // once in (PlaceTab()).
  KoanWorkspaceController* spaces = fresh ? nullptr : SpacesOf(window);
  const bool has_spaces = spaces && !spaces->GetSpaces().empty();
  const std::optional<tab_groups::TabGroupId> space =
      has_spaces ? ProfileSpace(*spaces, dir) : std::nullopt;
  if (space && foreground) {
    spaces->SwitchTo(*space);
  }

  if (browser != window) {
    // An index into another window's tabs.
    params->tabstrip_index = -1;
  }
  params->browser = window;
  params->contents_to_insert = std::move(owned);
  params->switch_to_singleton_tab = nullptr;
  params->disposition = foreground ? WindowOpenDisposition::kNewForegroundTab
                                   : WindowOpenDisposition::kNewBackgroundTab;
  // An Essential (pinned) is in no Space.
  params->group = (params->tabstrip_add_types & AddTabTypes::ADD_PINNED)
                      ? std::nullopt
                      : space;
  if (fresh) {
    params->window_action = NavigateParams::WindowAction::kShowWindow;
  }
  // Not into an app of the host's.
  if (!params->web_app_navigation_data) {
    params->web_app_navigation_data.emplace();
  }
  params->web_app_navigation_data->SetNavigationCapturingForceOff(true);
  {
    base::AutoReset<bool> navigating(&g_navigating, true);
    Navigate(params);
  }
  if (params->navigated_or_inserted_contents != contents) {
    // Not added (the window is closing): `contents` went with the params.
    return base::WeakPtr<content::NavigationHandle>();
  }
  base::WeakPtr<content::NavigationHandle> handle;
  if (load) {
    handle = contents->GetController().LoadURLWithParams(*load);
  }
  if (!space) {
    if (has_spaces) {
      if (tabs::TabInterface* tab =
              tabs::TabInterface::MaybeGetFromContents(contents)) {
        PlaceTab(tab, dir, foreground);
      }
    } else {
      tabs::TabInterface* tab =
          tabs::TabInterface::MaybeGetFromContents(contents);
      PlaceTabSoon(contents->GetWeakPtr(),
                   tab ? tab->GetHandle() : tabs::TabHandle(), dir, foreground,
                   /*hops=*/1, /*checks=*/5, window->GetWeakPtr());
    }
  }
  return handle;
}

Profile* UseHostProfileForWindow(BrowserWindowCreateParams& params) {
  Profile* profile = &*params.profile;
  if (params.type != BrowserWindowInterface::TYPE_NORMAL ||
      !IsHosted(profile)) {
    return nullptr;
  }
  Profile* host = HostProfile();
  if (!host) {
    return nullptr;
  }
  params.profile = raw_ref<Profile>(*host);
  // The window is for the profile's tabs: no session of the host's comes
  // back with it.
  params.should_trigger_session_restore = false;
  return profile;
}

void WillHostProfileTabs(BrowserWindowInterface* window, Profile* profile) {
  if (!window || !IsHosted(profile)) {
    return;
  }
  std::vector<HostedWindow>& windows = HostedWindows();
  if (windows.empty()) {
    // Only for this task, and the next: later tabs of the window are its
    // own. (A caller that makes its window with the callback form of
    // CreateBrowserWindow() opens its tabs in a task posted after this one.)
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce([] {
          base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
              FROM_HERE, base::BindOnce([] { HostedWindows().clear(); }));
        }));
  }
  std::erase_if(windows, [window](const HostedWindow& hosted) {
    return !hosted.window || hosted.window.get() == window;
  });
  windows.push_back({window->GetWeakPtr(), profile->GetPath()});
}

BrowserWindowInterface* FindHostWindowForProfile(Profile* profile) {
  if (!IsHosted(profile)) {
    return nullptr;
  }
  Profile* host = HostProfile();
  BrowserWindowInterface* window = host ? LastHostWindow(host) : nullptr;
  WillHostProfileTabs(window, profile);
  return window;
}

base::ScopedClosureRunner HostProfileTabsInScope(BrowserWindowInterface* window,
                                                 Profile* profile) {
  if (!window || !IsHosted(profile) || window->GetProfile() != HostProfile()) {
    return {};
  }
  WillHostProfileTabs(window, profile);
  return base::ScopedClosureRunner(base::BindOnce(
      [](base::WeakPtr<BrowserWindowInterface> window) {
        std::erase_if(HostedWindows(), [&window](const HostedWindow& hosted) {
          return !hosted.window || hosted.window.get() == window.get();
        });
      },
      window->GetWeakPtr()));
}

bool PrepareReparentAcrossProfiles(BrowserWindowInterface* source,
                                   content::WebContents* contents,
                                   BrowserWindowInterface* target) {
  if (!real_profiles::IsEnabled() ||
      source->GetProfile() == target->GetProfile()) {
    return false;
  }
  Profile* profile = Profile::FromBrowserContext(contents->GetBrowserContext());
  if (!IsHosted(profile)) {
    return false;
  }
  // Open in App: into the profile's own app window.
  if (target->GetProfile() == profile) {
    return true;
  }
  // Open in Koan: into a Koan window, in a Space of the profile.
  if (target->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      target->GetProfile() != HostProfile()) {
    return false;
  }
  const std::string dir = real_profiles::DirOf(profile);
  KoanWorkspaceController* spaces = SpacesOf(target);
  if (spaces) {
    if (const std::optional<tab_groups::TabGroupId> space =
            ProfileSpace(*spaces, dir)) {
      // The tab joins the Space shown.
      spaces->SwitchTo(*space);
    }
  }
  // Else (and for a window that has just opened) after the window's next
  // update, which the move posts.
  PlaceTabSoon(contents->GetWeakPtr(), tabs::TabHandle(), dir, /*show=*/true,
               /*hops=*/2, /*checks=*/5, target->GetWeakPtr());
  return true;
}

base::FilePath StartupProfileDirectory(const base::CommandLine& command_line,
                                       const base::FilePath& dir) {
  if (dir.empty() || command_line.HasSwitch(switches::kAppId) ||
      command_line.HasSwitch(switches::kApp) ||
      command_line.HasSwitch(switches::kAppLaunchUrlForShortcutsMenuItem)) {
    return dir;
  }
  PrefService* local_state = g_browser_process->local_state();
  return local_state && real_profiles::IsHostedProfilePath(*local_state, dir)
             ? base::FilePath()
             : dir;
}

base::ScopedClosureRunner WillOpenStartupTabs(
    const base::CommandLine& command_line) {
  if (!real_profiles::IsEnabled() || command_line.HasSwitch(switches::kAppId) ||
      command_line.HasSwitch(switches::kApp) ||
      command_line.HasSwitch(switches::kAppLaunchUrlForShortcutsMenuItem)) {
    return base::ScopedClosureRunner();
  }
  const base::FilePath dir =
      command_line.GetSwitchValuePath(switches::kProfileDirectory);
  Profile* profile = dir.empty()
                         ? nullptr
                         : real_profiles::GetLoadedProfile(dir.AsUTF8Unsafe());
  if (!IsHosted(profile)) {
    return base::ScopedClosureRunner();
  }
  StartupProfilePath() = profile->GetPath();
  return base::ScopedClosureRunner(
      base::BindOnce([] { StartupProfilePath().clear(); }));
}

base::DictValue WithPinnedTabProfile(content::WebContents* contents,
                                     base::DictValue tab) {
  if (!contents || !real_profiles::IsEnabled()) {
    return tab;
  }
  const std::string dir = real_profiles::DirOf(
      Profile::FromBrowserContext(contents->GetBrowserContext()));
  if (!dir.empty()) {
    tab.Set(kTabProfileSessionKey, dir);
  }
  return tab;
}

std::string PinnedTabProfileOf(const base::DictValue& tab) {
  const std::string* dir = tab.FindString(kTabProfileSessionKey);
  return dir ? *dir : std::string();
}

std::optional<base::ScopedClosureRunner> OpenStartupTabInProfile(
    BrowserWindowInterface* window,
    const std::string& dir) {
  if (dir.empty() || !real_profiles::IsEnabled()) {
    return base::ScopedClosureRunner();
  }
  Profile* profile = real_profiles::GetLoadedProfile(dir);
  if (!window || !IsHosted(profile) ||
      window->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      window->GetProfile() != HostProfile()) {
    return std::nullopt;
  }
  // NavigateInHostWindow() makes the tab in `profile`; pinned, it stays in no
  // Space.
  return HostProfileTabsInScope(window, profile);
}

}  // namespace koan
