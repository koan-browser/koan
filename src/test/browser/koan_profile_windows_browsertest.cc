// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// Real profiles have no windows of their own (#751, features::
// kKoanRealProfiles, koan/browser/ui/views/koan_profile_windows.h): every
// path that would open a normal window of a Koan profile opens a tab of it in
// a Koan window instead, in a Space of it; its popup and app windows stay its
// own; Open in App works on its tabs; --profile-directory of it starts one
// Koan window; it is never the last used or a last active profile; and
// Chromium's profile UI is locked. With the flag off nothing changes.

#include <memory>
#include <optional>
#include <string>

#include "base/functional/bind.h"
#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/values.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/extensions/api/tabs/windows_api.h"
#include "chrome/browser/extensions/browser_window_util.h"
#include "chrome/browser/extensions/extension_tab_util.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_test_util.h"
#include "chrome/browser/ui/actions/chrome_action_id.h"
#include "chrome/browser/ui/browser_actions.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/profiles/profile_picker.h"
#include "chrome/browser/ui/singleton_tabs.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/web_applications/web_app_launch_utils.h"
#include "chrome/browser/web_applications/test/os_integration_test_override_impl.h"
#include "chrome/browser/web_applications/test/web_app_install_test_utils.h"
#include "chrome/browser/web_applications/web_app_provider.h"
#include "chrome/common/chrome_constants.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "extensions/browser/api_test_utils.h"
#include "extensions/common/extension.h"
#include "extensions/common/extension_builder.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_profile_windows.h"
#include "koan/browser/ui/views/koan_space_profiles.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "ui/actions/actions.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace koan {

namespace {

// The folder the first Koan profile of a fresh "User Data" gets.
constexpr char kFirstDir[] = "Profile 1";

// The normal windows open, of `profile` or of any profile (null).
size_t NormalWindows(Profile* profile = nullptr) {
  size_t count = 0;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* window) {
        if (window->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
            (!profile || window->GetProfile() == profile)) {
          ++count;
        }
        return true;
      });
  return count;
}

// A normal window other than `other`.
BrowserWindowInterface* OtherNormalWindow(BrowserWindowInterface* other) {
  BrowserWindowInterface* found = nullptr;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* window) {
        if (window != other &&
            window->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
          found = window;
        }
        return !found;
      });
  return found;
}

// The Space `contents`' tab is in, in its window.
std::optional<KoanWorkspaceController::SpaceInfo> SpaceOf(
    content::WebContents* contents) {
  tabs::TabInterface* tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  if (!tab || !tab->GetGroup()) {
    return std::nullopt;
  }
  KoanWorkspaceController* spaces = GetSpaces(tab->GetBrowserWindowInterface());
  return spaces ? spaces->GetSpace(*tab->GetGroup()) : std::nullopt;
}

// Whether `contents`' tab is in a Space of the Koan profile `dir`.
bool InSpaceOf(content::WebContents* contents, const std::string& dir) {
  const std::optional<KoanWorkspaceController::SpaceInfo> space =
      SpaceOf(contents);
  return space && space->profile == dir;
}

// Whether `window` has Spaces: Zen's New Blank Window, which a link opened in
// a new window is while other windows are synced, has none.
bool HasSpaces(BrowserWindowInterface* window) {
  KoanWorkspaceController* spaces = GetSpaces(window);
  return spaces && spaces->IsEnabled();
}

// The tabs of `profile` in `window`.
int TabsOf(BrowserWindowInterface* window, Profile* profile) {
  int count = 0;
  for (tabs::TabInterface* tab : *window->GetTabStripModel()) {
    if (tab->GetContents()->GetBrowserContext() == profile) {
      ++count;
    }
  }
  return count;
}

class KoanProfileWindowsBrowserTest : public InProcessBrowserTest {
 public:
  KoanProfileWindowsBrowserTest() {
    features_.InitAndEnableFeature(features::kKoanRealProfiles);
  }

 protected:
  Profile* host() { return browser()->GetProfile(); }

  // Settings' New Profile, then its load.
  Profile* Create(const std::u16string& name, std::string* dir) {
    const std::optional<std::string> made = CreateSpaceProfile(host(), name);
    if (!made) {
      return nullptr;
    }
    *dir = *made;
    if (!base::test::RunUntil([&] {
          return real_profiles::GetLoadedProfile(*made) != nullptr;
        })) {
      return nullptr;
    }
    return real_profiles::GetLoadedProfile(*made);
  }

  void CommitLocalState() {
    base::RunLoop local_state;
    g_browser_process->local_state()->CommitPendingWrite(
        local_state.QuitClosure());
    local_state.Run();
  }

 private:
  base::test::ScopedFeatureList features_;
};

// Navigate() with no window (a service worker's clients.openWindow(), CDP's
// Target.createTarget, a download opened in the browser): a tab of the
// profile in the Koan window, in a new Space of it, which the next one joins.
IN_PROC_BROWSER_TEST_F(KoanProfileWindowsBrowserTest,
                       NavigateWithNoWindowOpensATabInItsSpace) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);

  NavigateParams params(work, GURL("chrome://version/"),
                        ui::PAGE_TRANSITION_LINK);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  Navigate(&params);
  EXPECT_EQ(browser(), params.browser);
  content::WebContents* first = params.navigated_or_inserted_contents;
  ASSERT_TRUE(first);
  EXPECT_EQ(work, first->GetBrowserContext());
  EXPECT_EQ(0u, NormalWindows(work));
  EXPECT_EQ(1u, NormalWindows());
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  std::optional<KoanWorkspaceController::SpaceInfo> space = SpaceOf(first);
  ASSERT_TRUE(space);
  EXPECT_EQ(dir, space->profile);
  EXPECT_EQ(u"Work", space->name);
  EXPECT_TRUE(space->active);
  EXPECT_EQ(first, browser()->GetTabStripModel()->GetActiveWebContents());

  // The next one opens in that Space, also from another Space.
  GetSpaces(browser())->Cycle(/*forward=*/true);
  ASSERT_TRUE(InSpaceOf(browser()->GetTabStripModel()->GetActiveWebContents(),
                        std::string()));
  NavigateParams again(work, GURL("chrome://version/?again"),
                       ui::PAGE_TRANSITION_LINK);
  again.disposition = WindowOpenDisposition::kNewForegroundTab;
  Navigate(&again);
  ASSERT_TRUE(again.navigated_or_inserted_contents);
  EXPECT_EQ(work, again.navigated_or_inserted_contents->GetBrowserContext());
  ASSERT_TRUE(SpaceOf(again.navigated_or_inserted_contents));
  EXPECT_EQ(space->id, SpaceOf(again.navigated_or_inserted_contents)->id);
  EXPECT_EQ(2u, GetSpaces(browser())->GetSpaces().size());
  EXPECT_EQ(0u, NormalWindows(work));
}

// A background tab of the profile gets its Space without being shown.
IN_PROC_BROWSER_TEST_F(KoanProfileWindowsBrowserTest,
                       BackgroundTabGetsItsSpaceUnshown) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  content::WebContents* shown =
      browser()->GetTabStripModel()->GetActiveWebContents();

  NavigateParams params(work, GURL("chrome://version/"),
                        ui::PAGE_TRANSITION_LINK);
  params.disposition = WindowOpenDisposition::kNewBackgroundTab;
  Navigate(&params);
  content::WebContents* contents = params.navigated_or_inserted_contents;
  ASSERT_TRUE(contents);
  EXPECT_EQ(work, contents->GetBrowserContext());
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  ASSERT_TRUE(SpaceOf(contents));
  EXPECT_EQ(dir, SpaceOf(contents)->profile);
  EXPECT_FALSE(SpaceOf(contents)->active);
  EXPECT_EQ(shown, browser()->GetTabStripModel()->GetActiveWebContents());
  EXPECT_EQ(0u, NormalWindows(work));
}

// kNewWindow with no window: a Koan window of its own (a New Blank Window, by
// Zen's rule for a link's new window, or one with a Space of the profile).
IN_PROC_BROWSER_TEST_F(KoanProfileWindowsBrowserTest,
                       NewWindowWithNoWindowIsAKoanWindow) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);

  NavigateParams params(work, GURL("chrome://version/"),
                        ui::PAGE_TRANSITION_LINK);
  params.disposition = WindowOpenDisposition::kNewWindow;
  Navigate(&params);
  ASSERT_TRUE(params.browser);
  EXPECT_NE(browser(), params.browser);
  EXPECT_EQ(host(), params.browser->GetProfile());
  EXPECT_EQ(BrowserWindowInterface::TYPE_NORMAL, params.browser->GetType());
  content::WebContents* contents = params.navigated_or_inserted_contents;
  ASSERT_TRUE(contents);
  EXPECT_EQ(work, contents->GetBrowserContext());
  EXPECT_EQ(0u, NormalWindows(work));
  EXPECT_EQ(2u, NormalWindows());
  if (HasSpaces(params.browser)) {
    EXPECT_TRUE(base::test::RunUntil([&] { return InSpaceOf(contents, dir); }));
  }
}

// chrome::NewEmptyWindow() for the profile (New Window in one of its app
// windows, the Dock's New Window after one): a Koan window whose new tab is
// the profile's, in a Space of it.
IN_PROC_BROWSER_TEST_F(KoanProfileWindowsBrowserTest,
                       NewEmptyWindowIsAKoanWindow) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);

  chrome::NewEmptyWindow(work);
  ASSERT_TRUE(base::test::RunUntil([&] { return NormalWindows() == 2u; }));
  EXPECT_EQ(0u, NormalWindows(work));
  BrowserWindowInterface* window = OtherNormalWindow(browser());
  ASSERT_TRUE(window);
  EXPECT_EQ(host(), window->GetProfile());
  // Its new tab page is the window's Space's empty tab, the host's until #752
  // (#750), and the window has a Space of the profile. (Which Space it shows
  // is window sync's once the window joins it.)
  EXPECT_TRUE(base::test::RunUntil([&] {
    KoanWorkspaceController* spaces = GetSpaces(window);
    if (!spaces) {
      return false;
    }
    for (const KoanWorkspaceController::SpaceInfo& space :
         spaces->GetSpaces()) {
      if (space.profile == dir) {
        return true;
      }
    }
    return false;
  })) << base::JoinString(SpaceNames(window), u",");
  EXPECT_EQ(0u, NormalWindows(work));
}

// chrome:// pages opened for the profile (ShowSingletonTab(), Settings,
// History, Downloads): in its Space of the Koan window, once.
IN_PROC_BROWSER_TEST_F(KoanProfileWindowsBrowserTest,
                       ChromePagesOfTheProfileOpenOnceInItsSpace) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);

  const GURL page("chrome://version/");
  ShowSingletonTab(work, page);
  EXPECT_EQ(0u, NormalWindows(work));
  EXPECT_EQ(1u, NormalWindows());
  EXPECT_EQ(1, TabsOf(browser(), work));
  content::WebContents* contents =
      browser()->GetTabStripModel()->GetActiveWebContents();
  EXPECT_EQ(work, contents->GetBrowserContext());
  EXPECT_TRUE(base::test::RunUntil([&] { return InSpaceOf(contents, dir); }));

  // Again, from the Default Space: the same tab, shown.
  GetSpaces(browser())->Cycle(/*forward=*/true);
  ASSERT_NE(contents, browser()->GetTabStripModel()->GetActiveWebContents());
  ShowSingletonTab(work, page);
  EXPECT_EQ(1, TabsOf(browser(), work));
  EXPECT_EQ(contents, browser()->GetTabStripModel()->GetActiveWebContents());
  EXPECT_EQ(0u, NormalWindows(work));
}

// An extension of the profile: a tab it opens with no window of its own
// (GetLastActiveNormalBrowserWithProfile(): runtime.openOptionsPage, a page's
// window.open, OpenTabHelper) opens in the Koan window; windows.create makes a
// Koan window. Both tabs are the profile's. (tabs.create with no window of the
// profile fails upstream with "No current window", as before: the tabs API's
// windows are #754's.)
IN_PROC_BROWSER_TEST_F(KoanProfileWindowsBrowserTest,
                       ExtensionTabsAndWindowsOpenInItsSpaces) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  scoped_refptr<const extensions::Extension> extension =
      extensions::ExtensionBuilder("Work tabs").Build();

  BrowserWindowInterface* found =
      extensions::browser_window_util::GetLastActiveNormalBrowserWithProfile(
          *work, /*include_incognito_or_parent=*/false);
  EXPECT_EQ(browser(), found);
  ASSERT_TRUE(found);
  NavigateParams open_tab(found, GURL("about:blank"), ui::PAGE_TRANSITION_LINK);
  open_tab.disposition = WindowOpenDisposition::kNewForegroundTab;
  Navigate(&open_tab);
  ASSERT_TRUE(open_tab.navigated_or_inserted_contents);
  EXPECT_EQ(work, open_tab.navigated_or_inserted_contents->GetBrowserContext());
  EXPECT_TRUE(InSpaceOf(open_tab.navigated_or_inserted_contents, dir));
  EXPECT_EQ(0u, NormalWindows(work));
  EXPECT_EQ(1u, NormalWindows());
  EXPECT_EQ(1, TabsOf(browser(), work));

  // A page (an empty one would be the new window's Space's empty tab, the
  // host's, #750).
  embedded_test_server()->RegisterRequestHandler(base::BindRepeating(
      [](const net::test_server::HttpRequest&)
          -> std::unique_ptr<net::test_server::HttpResponse> {
        auto response = std::make_unique<net::test_server::BasicHttpResponse>();
        response->set_content_type("text/html");
        response->set_content("<!doctype html><title>Work page</title>");
        return response;
      }));
  ASSERT_TRUE(embedded_test_server()->Start());
  const GURL page = embedded_test_server()->GetURL("/work");
  auto create_window =
      base::MakeRefCounted<extensions::WindowsCreateFunction>();
  create_window->set_extension(extension.get());
  std::optional<base::Value> window =
      extensions::api_test_utils::RunFunctionAndReturnSingleResult(
          create_window.get(),
          base::StrCat({R"([{"url": ")", page.spec(), R"("}])"}), work);
  ASSERT_TRUE(window && window->is_dict());
  EXPECT_EQ(0u, NormalWindows(work));
  ASSERT_EQ(2u, NormalWindows());
  BrowserWindowInterface* made = OtherNormalWindow(browser());
  ASSERT_TRUE(made);
  EXPECT_EQ(host(), made->GetProfile());
  EXPECT_EQ(extensions::ExtensionTabUtil::GetWindowId(made),
            window->GetDict().FindInt("id"));
  EXPECT_EQ(1, TabsOf(made, work));
  // (The window may take the first one's Spaces, Work's too, once it joins
  // window sync.)
  EXPECT_TRUE(base::test::RunUntil([&] {
    for (tabs::TabInterface* tab : *made->GetTabStripModel()) {
      if (tab->GetContents()->GetBrowserContext() == work) {
        return InSpaceOf(tab->GetContents(), dir);
      }
    }
    return false;
  }));
}

// Open Link in New Window on a tab of the profile: a Koan window, and the
// link opens in the profile there.
IN_PROC_BROWSER_TEST_F(KoanProfileWindowsBrowserTest,
                       LinkInNewWindowFromItsTabStaysInTheProfile) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  content::WebContents* source =
      OpenTabInProfileSpace(work, GURL("about:blank"));
  ASSERT_TRUE(source);
  EXPECT_EQ(work, source->GetBrowserContext());

  NavigateParams params(browser(), GURL("about:blank#linked"),
                        ui::PAGE_TRANSITION_LINK);
  params.source_contents = source;
  params.disposition = WindowOpenDisposition::kNewWindow;
  Navigate(&params);
  ASSERT_TRUE(params.browser);
  EXPECT_NE(browser(), params.browser);
  EXPECT_EQ(host(), params.browser->GetProfile());
  content::WebContents* linked = params.navigated_or_inserted_contents;
  ASSERT_TRUE(linked);
  EXPECT_EQ(work, linked->GetBrowserContext());
  EXPECT_EQ(0u, NormalWindows(work));
  if (HasSpaces(params.browser)) {
    EXPECT_TRUE(base::test::RunUntil([&] { return InSpaceOf(linked, dir); }));
  }
}

// Browser::Create() itself: a normal window of the profile is a Koan window;
// its popup and app windows stay its own. A popup window doesn't make it a
// last active profile.
IN_PROC_BROWSER_TEST_F(KoanProfileWindowsBrowserTest,
                       OnlyNormalWindowsBecomeTheHosts) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);

  BrowserWindowInterface* normal =
      CreateBrowserWindow(BrowserWindowCreateParams(*work, true));
  ASSERT_TRUE(normal);
  EXPECT_EQ(host(), normal->GetProfile());

  BrowserWindowInterface* popup = CreateBrowserWindow(BrowserWindowCreateParams(
      BrowserWindowInterface::TYPE_POPUP, *work, true));
  ASSERT_TRUE(popup);
  EXPECT_EQ(work, popup->GetProfile());
  EXPECT_EQ(0u, NormalWindows(work));

  const base::ListValue& last_active =
      g_browser_process->local_state()->GetList(prefs::kProfilesLastActive);
  ASSERT_EQ(1u, last_active.size());
  EXPECT_EQ(chrome::kInitialProfile, last_active[0].GetString());
}

// Stored state from before (a profile active in an older run): never the last
// used profile, nor one of the last active ones, so no start opens it.
IN_PROC_BROWSER_TEST_F(KoanProfileWindowsBrowserTest,
                       NeverTheLastUsedOrALastActiveProfile) {
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  PrefService* local_state = g_browser_process->local_state();
  local_state->SetString(prefs::kProfileLastUsed, dir);
  EXPECT_EQ(base::FilePath::FromASCII(chrome::kInitialProfile),
            ProfileManager::GetLastUsedProfileBaseName());
  {
    ScopedListPrefUpdate update(local_state, prefs::kProfilesLastActive);
    update->clear();
    update->Append(chrome::kInitialProfile);
    update->Append(dir);
  }
  const std::vector<Profile*> last_opened =
      ProfileManager::GetLastOpenedProfiles();
  ASSERT_EQ(1u, last_opened.size());
  EXPECT_EQ(host(), last_opened[0]);
}

// Chromium's profile UI: Ctrl+Shift+M (the avatar menu), the app menu's
// Profile submenu and its Add, Manage profiles, Guest and Close profile do
// nothing and aren't offered; its pages open Koan's Profiles settings.
IN_PROC_BROWSER_TEST_F(KoanProfileWindowsBrowserTest,
                       ChromiumsProfileUiIsLocked) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  ASSERT_TRUE(Create(u"Work", &dir));
  for (int command :
       {IDC_SHOW_AVATAR_MENU, IDC_MANAGE_CHROME_PROFILES, IDC_ADD_NEW_PROFILE,
        IDC_OPEN_GUEST_PROFILE, IDC_CLOSE_PROFILE}) {
    chrome::ExecuteCommand(browser(), command);
  }
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(ProfilePicker::IsOpen());
  EXPECT_FALSE(browser()->IsDeleteScheduled());
  EXPECT_EQ(1u, NormalWindows());
  if (actions::ActionItem* submenu = actions::ActionManager::Get().FindAction(
          kActionProfileSubmenu,
          BrowserActions::From(browser())->root_action_item())) {
    EXPECT_FALSE(submenu->GetVisible());
  }

  for (const char* url :
       {"chrome://profile-picker/", "chrome://settings/manageProfile"}) {
    EXPECT_TRUE(content::NavigateToURL(
        browser()->GetTabStripModel()->GetActiveWebContents(), GURL(url),
        GURL("chrome://settings/koan/tabs")))
        << url;
  }
}

// A profile Koan doesn't list (made by Chromium itself) keeps its windows.
IN_PROC_BROWSER_TEST_F(KoanProfileWindowsBrowserTest,
                       AnUnlistedProfileKeepsItsWindows) {
  ProfileManager* manager = g_browser_process->profile_manager();
  Profile& other = profiles::testing::CreateProfileSync(
      manager, manager->GenerateNextProfileDirectoryPath());
  NavigateParams params(&other, GURL("about:blank"), ui::PAGE_TRANSITION_LINK);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  Navigate(&params);
  ASSERT_TRUE(params.browser);
  EXPECT_EQ(&other, params.browser->GetProfile());
  EXPECT_EQ(1u, NormalWindows(&other));
}

// Open in App on a tab of the profile (the audit's crash row 7:
// ReparentWebContentsIntoBrowserImpl()'s CHECK that both windows are of one
// profile): the profile's app window takes it; Open in Koan brings it back
// into a Koan window, in a Space of the profile.
class KoanProfileWindowsAppBrowserTest : public KoanProfileWindowsBrowserTest {
 private:
  web_app::OsIntegrationTestOverrideBlockingRegistration os_integration_;
};

IN_PROC_BROWSER_TEST_F(KoanProfileWindowsAppBrowserTest,
                       OpenInAppAndBackOnATabOfTheProfile) {
  // Every path is the app's page (the test data isn't needed).
  embedded_test_server()->RegisterRequestHandler(base::BindRepeating(
      [](const net::test_server::HttpRequest&)
          -> std::unique_ptr<net::test_server::HttpResponse> {
        auto response = std::make_unique<net::test_server::BasicHttpResponse>();
        response->set_content_type("text/html");
        response->set_content("<!doctype html><title>Work app</title>");
        return response;
      }));
  ASSERT_TRUE(embedded_test_server()->Start());
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  web_app::test::WaitUntilReady(web_app::WebAppProvider::GetForTest(work));
  const GURL app_url = embedded_test_server()->GetURL("/koan-app/");
  const webapps::AppId app_id =
      web_app::test::InstallDummyWebApp(work, "Work app", app_url);

  content::WebContents* contents = OpenTabInProfileSpace(work, app_url);
  ASSERT_TRUE(contents);
  EXPECT_TRUE(content::WaitForLoadStop(contents));
  ASSERT_EQ(browser(), tabs::TabInterface::GetFromContents(contents)
                           ->GetBrowserWindowInterface());

  BrowserWindowInterface* app =
      web_app::ReparentWebContentsIntoAppBrowser(contents, app_id);
  ASSERT_TRUE(app);
  EXPECT_EQ(work, app->GetProfile());
  EXPECT_EQ(BrowserWindowInterface::TYPE_APP, app->GetType());
  EXPECT_EQ(app, tabs::TabInterface::GetFromContents(contents)
                     ->GetBrowserWindowInterface());

  BrowserWindowInterface* back = chrome::OpenInChrome(app);
  ASSERT_TRUE(back);
  EXPECT_EQ(host(), back->GetProfile());
  EXPECT_EQ(BrowserWindowInterface::TYPE_NORMAL, back->GetType());
  EXPECT_EQ(back, tabs::TabInterface::GetFromContents(contents)
                      ->GetBrowserWindowInterface());
  EXPECT_EQ(work, contents->GetBrowserContext());
  EXPECT_EQ(0u, NormalWindows(work));
  EXPECT_TRUE(base::test::RunUntil([&] { return InSpaceOf(contents, dir); }));
}

// Several Koan profiles: the next start shows no profile picker, one Koan
// window.
IN_PROC_BROWSER_TEST_F(KoanProfileWindowsBrowserTest,
                       PRE_NoPickerWithSeveralProfiles) {
  std::string first;
  std::string second;
  ASSERT_TRUE(Create(u"Work", &first));
  ASSERT_TRUE(Create(u"Play", &second));
  CommitLocalState();
}

IN_PROC_BROWSER_TEST_F(KoanProfileWindowsBrowserTest,
                       NoPickerWithSeveralProfiles) {
  EXPECT_EQ(2u, real_profiles::GetProfiles().size());
  EXPECT_FALSE(ProfilePicker::IsOpen());
  EXPECT_EQ(1u, NormalWindows());
  EXPECT_EQ(base::FilePath::FromASCII(chrome::kInitialProfile),
            host()->GetBaseName());
}

// --profile-directory naming a Koan profile: one Koan window, whose launch
// tab is the profile's, in a Space of it.
class KoanProfileWindowsStartupBrowserTest
    : public KoanProfileWindowsBrowserTest {
 public:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    KoanProfileWindowsBrowserTest::SetUpCommandLine(command_line);
    if (GetTestPreCount() == 0) {
      command_line->AppendSwitchASCII(switches::kProfileDirectory, kFirstDir);
    }
  }
};

IN_PROC_BROWSER_TEST_F(KoanProfileWindowsStartupBrowserTest,
                       PRE_ProfileDirectoryOpensOneKoanWindow) {
  std::string dir;
  ASSERT_TRUE(Create(u"Work", &dir));
  ASSERT_EQ(kFirstDir, dir);
  CommitLocalState();
}

IN_PROC_BROWSER_TEST_F(KoanProfileWindowsStartupBrowserTest,
                       ProfileDirectoryOpensOneKoanWindow) {
  Profile* work = real_profiles::GetLoadedProfile(kFirstDir);
  ASSERT_TRUE(work);
  EXPECT_EQ(base::FilePath::FromASCII(chrome::kInitialProfile),
            host()->GetBaseName());
  EXPECT_FALSE(ProfilePicker::IsOpen());
  EXPECT_EQ(1u, NormalWindows());
  EXPECT_EQ(0u, NormalWindows(work));
  content::WebContents* launch_tab =
      browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(launch_tab);
  EXPECT_EQ(work, launch_tab->GetBrowserContext());
  EXPECT_TRUE(
      base::test::RunUntil([&] { return InSpaceOf(launch_tab, kFirstDir); }));
}

// With the flag off nothing changes: another profile opens its own windows,
// and Chromium's profile pages are Chromium's.
class KoanProfileWindowsOffBrowserTest : public InProcessBrowserTest {
 public:
  KoanProfileWindowsOffBrowserTest() {
    features_.InitAndDisableFeature(features::kKoanRealProfiles);
  }

 private:
  base::test::ScopedFeatureList features_;
};

IN_PROC_BROWSER_TEST_F(KoanProfileWindowsOffBrowserTest, NothingChanges) {
  ProfileManager* manager = g_browser_process->profile_manager();
  Profile& other = profiles::testing::CreateProfileSync(
      manager, manager->GenerateNextProfileDirectoryPath());
  NavigateParams params(&other, GURL("about:blank"), ui::PAGE_TRANSITION_LINK);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  Navigate(&params);
  ASSERT_TRUE(params.browser);
  EXPECT_EQ(&other, params.browser->GetProfile());
  EXPECT_EQ(1u, NormalWindows(&other));
  content::WebContents* again =
      OpenTabInProfileSpace(&other, GURL("about:blank"));
  ASSERT_TRUE(again);
  EXPECT_EQ(
      params.browser,
      tabs::TabInterface::GetFromContents(again)->GetBrowserWindowInterface());
  EXPECT_EQ(1u, NormalWindows(&other));

  EXPECT_TRUE(content::NavigateToURL(
      browser()->GetTabStripModel()->GetActiveWebContents(),
      GURL("chrome://settings/manageProfile")));
}

}  // namespace

}  // namespace koan
