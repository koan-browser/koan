// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_space_containers.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_change_type.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/webui_url_constants.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/content/content_serialized_navigation_builder.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tabs/public/tab_group.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/restore_type.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/browser/visibility.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"
#include "content/public/common/url_constants.h"
#include "extensions/common/constants.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_containers.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/koan_switch_to_tab.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_session_data.h"
#include "koan/browser/ui/views/koan_space_profile_menu.h"
#include "koan/browser/ui/views/koan_space_routing.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_window_sync.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "ui/base/models/list_selection_model.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/gfx/range/range.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace koan {

namespace {

// A page a container can hold: a web page, about:, data:, blob:, file: and
// the new tab page (and so a Space's empty tab). Not chrome://settings and
// the like (nothing per site), extension pages (their own partition),
// DevTools, isolated apps.
bool IsContainerUrl(const GURL& url) {
  return url.is_empty() || url.SchemeIsHTTPOrHTTPS() ||
         url.SchemeIs(url::kAboutScheme) || url.SchemeIs(url::kDataScheme) ||
         url.SchemeIs(url::kBlobScheme) || url.SchemeIsFile() ||
         url == GURL(chrome::kChromeUINewTabURL);
}

// The container a tab was reopened in (ReopenInSpaceProfile()). A tab that
// is still in another one is never reopened in it again: whatever kept it
// out would do so each time, and every update would reload it.
class ReopenedInSpace : public content::WebContentsUserData<ReopenedInSpace> {
 public:
  ~ReopenedInSpace() override = default;

  const std::string& container() const { return container_; }
  // Whether the mismatch was logged already.
  bool logged = false;

 private:
  friend WebContentsUserData;
  ReopenedInSpace(content::WebContents* contents, std::string container)
      : WebContentsUserData(*contents), container_(std::move(container)) {}
  WEB_CONTENTS_USER_DATA_KEY_DECL();

  const std::string container_;
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(ReopenedInSpace);

// Whether `navigation` has committed a page (or has restored ones): not
// only the initial blank entry a new tab starts with.
bool HasPages(content::NavigationController& navigation) {
  const content::NavigationEntry* entry = navigation.GetLastCommittedEntry();
  return entry && !entry->IsInitialEntry();
}

// Writes `contents`' Koan data to the session again: the session learns of
// the new tab in the replace's notifications, after the data was set.
void RewriteSessionDataSoon(content::WebContents* contents) {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<content::WebContents> contents) {
            if (!contents) {
              return;
            }
            for (auto& [key, data] : GetTabSessionData(contents.get())) {
              SetTabSessionData(contents.get(), key, data);
            }
          },
          contents->GetWeakPtr()));
}

// The profile of `window`, for Switch to Tab: its active Space's container,
// Serialize()d (empty for Default); in a window without Spaces (Incognito,
// a quick window), its active tab's user container.
std::string ProfileOfWindow(BrowserWindowInterface* window) {
  TabStripModel* tab_strip = window->GetTabStripModel();
  if (KoanWorkspaceController* spaces =
          KoanWorkspaceController::FromTabStrip(tab_strip)) {
    if (const std::optional<tab_groups::TabGroupId> space =
            spaces->GetActiveSpace()) {
      const std::optional<containers::ContainerId> container =
          containers::SpaceContainerFromString(
              spaces->GetSpaceContainer(*space));
      return container ? containers::Serialize(*container) : std::string();
    }
  }
  const std::optional<containers::ContainerId> container =
      containers::ContainerOf(tab_strip->GetActiveWebContents());
  return container && container->kind == containers::ContainerKind::kUser
             ? containers::Serialize(*container)
             : std::string();
}

Profile* ProfileOf(content::BrowserContext* context) {
  return Profile::FromBrowserContext(context);
}

// Whether the profile of the window whose profile is `window_profile` is on,
// with real profiles: never off the record (Incognito has no Spaces, and its
// tabs are its own).
bool HasRealProfiles(Profile* window_profile) {
  return real_profiles::IsEnabled() && window_profile &&
         !window_profile->IsOffTheRecord();
}

// Whether Koan's windows of `window_profile` (the host) hold tabs of
// `profile`: the host's own, and Koan's real profiles. Never an
// off-the-record profile or one shutting down.
bool IsHostedProfile(Profile* profile, Profile* window_profile) {
  return profile && !profile->IsOffTheRecord() && !profile->ShutdownStarted() &&
         (profile == window_profile || !real_profiles::DirOf(profile).empty());
}

// A page that stays in the window's profile whichever Space it opens in:
// chrome://settings, whose Koan sections are the host's settings (#759 makes
// them per profile).
bool StaysInWindowProfile(const GURL& url) {
  return url.SchemeIs(content::kChromeUIScheme) &&
         url.host() == chrome::kChromeUISettingsHost;
}

// An extension's page or the SiteInstance chrome.tabs.create() names its
// extension by (OpenTabHelper::OpenTab()).
bool IsExtensionSite(content::SiteInstance* site_instance) {
  return site_instance && site_instance->GetSecurityPrincipal().SchemeIs(
                              extensions::kExtensionScheme);
}

// Where a new tab opens in a window with Spaces, as SiteInstanceForNewTab()
// has it: the Space asked for, else a page's tab next to its page (an
// Essential's in the active Space), any other in the active Space
// (PlaceUnindexedTab()); and the Space a route sends it to (only a tab for the
// active Space is routed: KoanSpaceRouting:: OnTabInserted() moves it once it
// is in).
struct Landing {
  std::optional<tab_groups::TabGroupId> space;
  std::optional<tab_groups::TabGroupId> routed;
};

Landing LandingOf(const NavigateParams& params,
                  const KoanWorkspaceController& spaces,
                  const GURL& url) {
  Landing landing;
  landing.space = spaces.GetActiveSpace();
  if (params.source_site_instance) {
    tabs::TabInterface* source_tab =
        params.source_contents
            ? tabs::TabInterface::MaybeGetFromContents(params.source_contents)
            : nullptr;
    if (source_tab &&
        source_tab->GetBrowserWindowInterface() == params.browser) {
      // An Essential's page's tab goes to the active Space.
      if (const std::optional<tab_groups::TabGroupId> group =
              source_tab->GetGroup()) {
        landing.space = group;
      }
    }
  }
  if (params.group) {
    landing.space = params.group;
  }
  if (landing.space && landing.space == spaces.GetActiveSpace()) {
    if (const std::optional<tab_groups::TabGroupId> routed =
            spaces.space_routing()->RouteFor(url,
                                             ScopedExternalLinks::IsActive());
        routed && routed != landing.space) {
      landing.routed = routed;
    }
  }
  return landing;
}

}  // namespace

bool IsOutsideSpaceProfile(BrowserWindowInterface* window,
                           content::WebContents* tab) {
  SwitchToTabCandidate candidate;
  candidate.agent = containers::IsAgentContents(tab);
  if (!window || candidate.agent) {
    return candidate.agent;
  }
  // Real profiles: never a tab of another profile than the one a tab for its
  // page would open in here (also chrome://settings and the like, which are
  // in a profile too).
  if (HasRealProfiles(window->GetProfile())) {
    KoanWorkspaceController* spaces =
        KoanWorkspaceController::FromTabStrip(window->GetTabStripModel());
    content::WebContents* active =
        window->GetTabStripModel()->GetActiveWebContents();
    Profile* here = spaces
                        ? ProfileForSpaceTab(window, spaces->GetActiveSpace(),
                                             tab->GetVisibleURL())
                    : active ? ProfileOf(active->GetBrowserContext())
                             : window->GetProfile();
    if (ProfileOf(tab->GetBrowserContext()) != here) {
      return true;
    }
  }
  candidate.container_page = IsContainerUrl(tab->GetVisibleURL());
  if (const std::optional<containers::ContainerId> container =
          containers::ContainerOf(tab)) {
    candidate.profile = containers::Serialize(*container);
  }
  return !CanSwitchToTab(ProfileOfWindow(window), candidate);
}

Profile* ProfileForSpaceTab(BrowserWindowInterface* window,
                            const std::optional<tab_groups::TabGroupId>& space,
                            const GURL& url) {
  Profile* window_profile = window->GetProfile();
  if (!HasRealProfiles(window_profile) || !space || StaysInWindowProfile(url)) {
    return window_profile;
  }
  KoanWorkspaceController* spaces =
      KoanWorkspaceController::FromTabStrip(window->GetTabStripModel());
  const std::string dir = spaces ? spaces->GetSpaceProfile(*space) : "";
  // Not loaded yet (a profile just made loads in the background): the
  // window's, until the Space's empty tab is matched again
  // (KoanWorkspaceController::MatchEmptyTabsToSpaceContainers()).
  Profile* profile =
      dir.empty() ? nullptr : real_profiles::GetLoadedProfile(dir);
  return IsHostedProfile(profile, window_profile) ? profile : window_profile;
}

Profile* ActiveProfileOf(BrowserWindowInterface* window) {
  Profile* window_profile = window->GetProfile();
  TabStripModel* tab_strip = window->GetTabStripModel();
  if (!HasRealProfiles(window_profile) || !tab_strip) {
    return window_profile;
  }
  if (KoanWorkspaceController* spaces =
          KoanWorkspaceController::FromTabStrip(tab_strip)) {
    return ProfileForSpaceTab(window, spaces->GetActiveSpace(), GURL());
  }
  content::WebContents* active = tab_strip->GetActiveWebContents();
  Profile* tab = active ? ProfileOf(active->GetBrowserContext()) : nullptr;
  return IsHostedProfile(tab, window_profile) ? tab : window_profile;
}

Profile* ProfileForNewTab(const NavigateParams& params, const GURL& url) {
  Profile* window_profile = params.browser->GetProfile();
  if (!HasRealProfiles(window_profile)) {
    return window_profile;
  }
  // Shares the opener's BrowsingInstance, so its profile.
  if (params.opener) {
    return ProfileOf(params.opener->GetBrowserContext());
  }
  content::SiteInstance* source = params.source_site_instance.get();
  if (IsExtensionSite(source)) {
    if (Profile* extension = ProfileOf(source->GetBrowserContext());
        IsHostedProfile(extension, window_profile)) {
      return extension;
    }
  }
  if (KoanWorkspaceController* spaces = KoanWorkspaceController::FromTabStrip(
          params.browser->GetTabStripModel())) {
    // An Essential opens in the active Space's grid, so its profile.
    if (params.tabstrip_add_types & AddTabTypes::ADD_PINNED) {
      return ProfileForSpaceTab(params.browser, spaces->GetActiveSpace(), url);
    }
    const Landing landing = LandingOf(params, *spaces, url);
    return ProfileForSpaceTab(
        params.browser,
        landing.routed
            ? landing.routed
            : (landing.space ? landing.space : spaces->GetActiveSpace()),
        url);
  }
  if (source &&
      params.browser->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
    if (Profile* page = ProfileOf(source->GetBrowserContext());
        IsHostedProfile(page, window_profile)) {
      return page;
    }
  }
  return window_profile;
}

Profile* ProfileForNavigation(NavigateParams& params,
                              content::WebContents* target) {
  Profile* window_profile = params.browser->GetProfile();
  if (!HasRealProfiles(window_profile)) {
    return window_profile;
  }
  if (target) {
    return ProfileOf(target->GetBrowserContext());
  }
  // The tab navigates itself (NormalizeDisposition() keeps a kCurrentTab
  // with a source in a window with tabs).
  if (params.disposition == WindowOpenDisposition::kCurrentTab &&
      params.source_contents && !params.browser->GetTabStripModel()->empty()) {
    Profile* tab_profile =
        ProfileOf(params.source_contents->GetBrowserContext());
    // The Space's empty tab is the window's, whatever the Space's profile:
    // until the session keeps a Space's tabs in their profile (#752), it is
    // what brings the Space back after a restart. A page loaded in it (a
    // bookmark, a dropped link) opens in a new tab of the Space's profile.
    tabs::TabInterface* tab =
        tabs::TabInterface::MaybeGetFromContents(params.source_contents);
    if (!tab || !IsEmptyTab(tab) ||
        tab->GetBrowserWindowInterface() != params.browser ||
        ProfileForSpaceTab(params.browser, tab->GetGroup(), params.url) ==
            tab_profile) {
      return tab_profile;
    }
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
  }
  return ProfileForNewTab(params, params.url);
}

void PlaceExtensionTab(Profile* profile, NavigateParams& params) {
  if (!params.browser || !HasRealProfiles(params.browser->GetProfile()) ||
      !IsHostedProfile(profile, params.browser->GetProfile()) ||
      (params.tabstrip_add_types & AddTabTypes::ADD_PINNED)) {
    return;
  }
  KoanWorkspaceController* spaces =
      KoanWorkspaceController::FromTabStrip(params.browser->GetTabStripModel());
  if (!spaces) {
    return;
  }
  const Landing landing = LandingOf(params, *spaces, params.url);
  const std::optional<tab_groups::TabGroupId> space =
      landing.routed
          ? landing.routed
          : (landing.space ? landing.space : spaces->GetActiveSpace());
  if (ProfileForSpaceTab(params.browser, space, params.url) == profile) {
    return;
  }
  TabStripModel* tab_strip = params.browser->GetTabStripModel();
  for (const KoanWorkspaceController::SpaceInfo& info : spaces->GetSpaces()) {
    if (ProfileForSpaceTab(params.browser, info.id, params.url) != profile ||
        !tab_strip->group_model() ||
        !tab_strip->group_model()->ContainsTabGroup(info.id)) {
      continue;
    }
    const gfx::Range tabs =
        tab_strip->group_model()->GetTabGroup(info.id)->ListTabs();
    params.group = info.id;
    params.tabstrip_index =
        static_cast<int>(params.browser->GetProfile()->GetPrefs()->GetBoolean(
                             prefs::kShowNewTabButtonTop)
                             ? tabs.start()
                             : tabs.end());
    return;
  }
}

content::BrowserContext* BrowserContextForNewTab(
    const NavigateParams& params,
    content::SiteInstance* site_instance) {
  if (site_instance && HasRealProfiles(params.browser->GetProfile())) {
    return site_instance->GetBrowserContext();
  }
  return params.browser->GetProfile();
}

bool IsFromOtherProfile(const NavigateParams& params) {
  if (!HasRealProfiles(params.initiating_profile)) {
    return false;
  }
  content::BrowserContext* source =
      params.source_site_instance
          ? params.source_site_instance->GetBrowserContext()
      : params.source_contents ? params.source_contents->GetBrowserContext()
                               : nullptr;
  return source && ProfileOf(source) != params.initiating_profile;
}

scoped_refptr<content::SiteInstance> SiteInstanceForNewTab(
    const NavigateParams& params,
    const GURL& url) {
  Profile* profile = params.browser->GetProfile();
  // Real profiles: a tab of a Space's profile starts there, in no container
  // (a Space with a real profile has none).
  if (HasRealProfiles(profile)) {
    if (Profile* tab_profile = ProfileForNewTab(params, url);
        tab_profile != profile) {
      return content::SiteInstance::Create(tab_profile);
    }
  }
  content::SiteInstance* source = params.source_site_instance.get();
  KoanWorkspaceController* spaces =
      KoanWorkspaceController::FromTabStrip(params.browser->GetTabStripModel());
  // No Spaces (Incognito, a New Blank Window), or an Essential: a page's tab
  // keeps the page's container, as before.
  if (!spaces || profile->IsOffTheRecord() ||
      (params.tabstrip_add_types & AddTabTypes::ADD_PINNED)) {
    return containers::SiteInstanceForNewTab(profile, source, url);
  }

  containers::NewTabFacts facts{.has_opener = params.opener != nullptr,
                                .container_url = IsContainerUrl(url)};
  // The Space the tab opens in: the one asked for, else a page's tab goes
  // next to its page (an Essential's to the active Space), any other in the
  // active Space (PlaceUnindexedTab()).
  std::optional<tab_groups::TabGroupId> space = spaces->GetActiveSpace();
  if (source) {
    facts.from_page = true;
    facts.from_agent =
        containers::IsAgentTab(params.source_contents) ||
        containers::IsAgentPartition(
            source->GetSecurityPrincipal().GetStoragePartitionConfig());
    tabs::TabInterface* source_tab =
        params.source_contents
            ? tabs::TabInterface::MaybeGetFromContents(params.source_contents)
            : nullptr;
    if (source_tab &&
        source_tab->GetBrowserWindowInterface() == params.browser) {
      space = source_tab->GetGroup();
      // An Essential's page's tab goes to the active Space.
      if (!space) {
        space = spaces->GetActiveSpace();
      }
    }
  }
  if (params.group) {
    space = params.group;
  }
  // Zen's Space routing (KoanSpaceRouting::OnTabInserted() moves the tab once
  // it is in): only a tab for the active Space is routed.
  if (space && space == spaces->GetActiveSpace()) {
    if (const std::optional<tab_groups::TabGroupId> routed =
            spaces->space_routing()->RouteFor(url,
                                              ScopedExternalLinks::IsActive());
        routed && routed != space) {
      facts.route_container = spaces->GetSpaceContainer(*routed);
    }
  }
  if (space) {
    facts.space_container = spaces->GetSpaceContainer(*space);
  }

  const std::optional<std::string> container =
      containers::NewTabContainer(facts);
  if (!container) {
    return containers::SiteInstanceForNewTab(profile, source, url);
  }
  const std::optional<containers::ContainerId> id =
      containers::SpaceContainerFromString(*container);
  if (!id) {
    // The default partition (upstream's SiteInstance).
    return nullptr;
  }
  return containers::CreateSiteInstance(
      profile, *id, url.SchemeIsHTTPOrHTTPS() ? url : GURL());
}

bool MustReopenInSpaceProfile(tabs::TabInterface* tab,
                              const std::string& space_container) {
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  // (Its page comes from another window, which has the tab in its Space's
  // profile; a reopen would lose what the placeholder is.)
  if (!contents || IsWindowSyncPlaceholder(contents)) {
    return false;
  }
  // Real profiles (#750): the swap below keeps the tab's profile
  // (TabModel::DiscardContents() checks it), so a tab of another profile
  // than its Space's stays where it is; moving it across is #756's.
  if (BrowserWindowInterface* window = tab->GetBrowserWindowInterface();
      window && HasRealProfiles(window->GetProfile()) &&
      ProfileOf(contents->GetBrowserContext()) !=
          ProfileForSpaceTab(window, tab->GetGroup(),
                             contents->GetVisibleURL())) {
    return false;
  }
  const std::optional<containers::ContainerId> container =
      containers::ContainerOf(contents);
  const std::string tab_container =
      container ? containers::Serialize(*container) : std::string();
  // (Most tabs: in their Space's profile.)
  if (tab_container == space_container) {
    return false;
  }
  if (ReopenedInSpace* reopened = ReopenedInSpace::FromWebContents(contents);
      reopened && reopened->container() == space_container) {
    if (!reopened->logged) {
      reopened->logged = true;
      LOG(WARNING) << "Koan: a tab reopened in its Space's profile ("
                   << space_container << ") is in \"" << tab_container << "\" ("
                   << contents->GetVisibleURL().scheme() << "); left there";
    }
    return false;
  }
  content::NavigationController& navigation = contents->GetController();
  containers::SpaceTabFacts facts{
      .agent =
          containers::IsAgentContents(contents) ||
          (container && container->kind == containers::ContainerKind::kAgent),
      .container_url = IsContainerUrl(contents->GetVisibleURL()),
      .opener_waiting = contents->HasOpener() && !HasPages(navigation) &&
                        !navigation.GetPendingEntry(),
      .space_container = space_container};
  if (container) {
    facts.tab_container = tab_container;
    facts.deleted_profile =
        container->kind == containers::ContainerKind::kUser &&
        SpaceContainerIfListed(
            Profile::FromBrowserContext(contents->GetBrowserContext()),
            facts.tab_container)
            .empty();
  }
  return containers::MustReopenInSpaceProfile(facts);
}

bool ReopenInSpaceProfile(tabs::TabInterface* tab,
                          const std::string& space_container) {
  if (!MustReopenInSpaceProfile(tab, space_container) ||
      !tab->GetBrowserWindowInterface()) {
    return false;
  }
  TabStripModel* model = tab->GetBrowserWindowInterface()->GetTabStripModel();
  content::WebContents* old_contents = tab->GetContents();
  if (model->closing_all() ||
      model->GetIndexOfTab(tab) == TabStripModel::kNoTab) {
    return false;
  }
  Profile* profile =
      Profile::FromBrowserContext(old_contents->GetBrowserContext());
  content::NavigationController& old_navigation = old_contents->GetController();
  // A new document on its way: where the reopened tab goes.
  content::NavigationEntry* pending = old_navigation.GetPendingEntry();
  const bool goes_to_pending = pending &&
                               old_navigation.GetPendingEntryIndex() == -1 &&
                               !pending->GetHasPostData();
  const GURL url =
      goes_to_pending ? pending->GetURL() : old_contents->GetVisibleURL();

  const std::optional<containers::ContainerId> container =
      containers::SpaceContainerFromString(space_container);
  content::WebContents::CreateParams params(
      profile, container ? containers::CreateSiteInstance(
                               profile, *container,
                               url.SchemeIsHTTPOrHTTPS() ? url : GURL())
                         : nullptr);
  // As a discard makes its tab's (TabLifecycleUnit::FinishDiscard()).
  params.initially_hidden =
      old_contents->GetVisibility() == content::Visibility::HIDDEN;
  params.desired_renderer_state =
      content::WebContents::CreateParams::kNoRendererProcess;
  params.last_active_time = old_contents->GetLastActiveTime();
  params.last_active_time_ticks = old_contents->GetLastActiveTimeTicks();
  std::unique_ptr<content::WebContents> contents =
      content::WebContents::Create(params);
  ReopenedInSpace::CreateForWebContents(contents.get(), space_container);

  // Its pages, as a session restore brings them back: serialized, so that no
  // entry keeps a SiteInstance (and so the partition) of the old profile. Not
  // a history with an about: page: going to that restored entry in the new
  // partition's SiteInstance, whose site isn't set yet, fails content's
  // CHECK that a BrowsingInstance keeps one partition (the navigation asks
  // for the SiteInstance's principal's, the default), and so does any
  // navigation after an about:blank that SiteInstance committed. Such a tab
  // loads its page afresh, without its back/forward list; an about: page as
  // the new tab page, which gives the SiteInstance its site, as a Space's
  // empty tab in a profile has it (MatchEmptyTabsToSpaceContainers()).
  bool restores = HasPages(old_navigation);
  for (int i = 0; restores && i < old_navigation.GetEntryCount(); ++i) {
    restores = !old_navigation.GetEntryAtIndex(i)->GetURL().SchemeIs(
        url::kAboutScheme);
  }
  if (restores) {
    std::vector<sessions::SerializedNavigationEntry> navigations;
    for (int i = 0; i < old_navigation.GetEntryCount(); ++i) {
      navigations.push_back(
          sessions::ContentSerializedNavigationBuilder::FromNavigationEntry(
              i, old_navigation.GetEntryAtIndex(i)));
    }
    std::vector<std::unique_ptr<content::NavigationEntry>> entries =
        sessions::ContentSerializedNavigationBuilder::ToNavigationEntries(
            navigations, profile);
    contents->GetController().Restore(
        old_navigation.GetLastCommittedEntryIndex(),
        content::RestoreType::kRestored, &entries);
  }
  if ((goes_to_pending || !restores) && url.is_valid() && !url.is_empty()) {
    content::NavigationController::LoadURLParams load(
        url.SchemeIs(url::kAboutScheme) ? GURL(chrome::kChromeUINewTabURL)
                                        : url);
    if (goes_to_pending) {
      load.referrer = pending->GetReferrer();
      load.transition_type = pending->GetTransitionType();
    } else {
      load.transition_type = ui::PAGE_TRANSITION_AUTO_TOPLEVEL;
    }
    contents->GetController().LoadURLWithParams(load);
  }
  // Koan's data (the Space's, the empty tab's mark, pinned, window sync's
  // item); the container's record is the new one's (OnTabInserted()).
  for (const auto& [key, data] : GetTabSessionData(old_contents)) {
    if (key != containers::kContainerSessionKey) {
      SetTabSessionData(contents.get(), key, data);
    }
  }

  content::WebContents* raw_contents = contents.get();
  std::unique_ptr<content::WebContents> replaced =
      model->DiscardWebContents(old_contents, std::move(contents));
  containers::OnTabInserted(raw_contents);
  RecordTabProfile(raw_contents);
  RewriteSessionDataSoon(raw_contents);
  // Shown: it loads now (a hidden one does when it is shown).
  if (raw_contents->GetVisibility() != content::Visibility::HIDDEN ||
      model->GetActiveTab() == tab) {
    raw_contents->GetController().LoadIfNecessary();
  }
  model->NotifyTabChanged(tab, TabChangeType::kAll);
  // The other pane of the split shown: upstream puts a split's pages in its
  // panes again only when the active tab changes
  // (BrowserView::OnActiveTabChanged(), which a replaced active tab gets).
  // The selection (several tabs moved at once) stays as it was.
  if (tabs::TabInterface* active = model->GetActiveTab();
      active && active != tab && tab->IsSplit() &&
      active->GetSplit() == tab->GetSplit()) {
    ui::ListSelectionModel selection =
        model->selection_model().GetListSelectionModel();
    model->ActivateTabAt(model->GetIndexOfTab(tab));
    model->SetSelectionFromModel(std::move(selection));
  }
  // After whatever the replace's notifications posted for it.
  base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
      FROM_HERE, std::move(replaced));
  return true;
}

}  // namespace koan
