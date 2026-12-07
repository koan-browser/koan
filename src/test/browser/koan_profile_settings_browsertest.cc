// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// Per-profile settings and Arc's delete rule (#759, tracker #742,
// .agent/notes/upstream/real-profiles.md "Per-profile settings"): with
// features::kKoanRealProfiles on, a profile can't be deleted while a Space
// uses it, Default never; a deleted profile's data and Recently Closed
// entries go; each profile has its own search engine and downloads folder;
// Koan's own settings are the host's, in a tab of a profile too and from a
// settings page of one; Clear Cache clears the active tab's profile. With
// the flag off nothing of it runs.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/run_loop.h"
#include "base/strings/stringprintf.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/download/download_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/sessions/tab_restore_service_load_waiter.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/pref_names.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/search_test_utils.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/policy/core/browser/developer_tools_availability.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/sessions/core/tab_restore_types.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/browsing_data_remover.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/url_constants.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_host_prefs.h"
#include "koan/browser/koan_new_tab_page.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/koan_renderer_switches.h"
#include "koan/browser/koan_tab_hooks.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_pinned_tabs.h"
#include "koan/browser/ui/views/koan_profile_windows.h"
#include "koan/browser/ui/views/koan_sidebar_tabs.h"
#include "koan/browser/ui/views/koan_space_profiles.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/common/koan_glance_trigger.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace koan {

namespace {

Profile* ProfileOf(content::WebContents* contents) {
  return contents ? Profile::FromBrowserContext(contents->GetBrowserContext())
                  : nullptr;
}

// Whether `service`'s Recently Closed has a tab at `url`, alone or in a
// closed window, group or split.
bool HasClosedTab(const sessions::TabRestoreService& service, const GURL& url) {
  const auto at = [&url](const sessions::tab_restore::Tab& tab) {
    for (const sessions::SerializedNavigationEntry& navigation :
         tab.navigations) {
      if (navigation.virtual_url() == url) {
        return true;
      }
    }
    return false;
  };
  const auto any_at =
      [&at](const std::vector<std::unique_ptr<sessions::tab_restore::Tab>>&
                tabs) {
        for (const std::unique_ptr<sessions::tab_restore::Tab>& tab : tabs) {
          if (at(*tab)) {
            return true;
          }
        }
        return false;
      };
  for (const std::unique_ptr<sessions::tab_restore::Entry>& entry :
       service.entries()) {
    switch (entry->type) {
      case sessions::tab_restore::Type::TAB:
        if (at(static_cast<const sessions::tab_restore::Tab&>(*entry))) {
          return true;
        }
        break;
      case sessions::tab_restore::Type::WINDOW:
        if (any_at(static_cast<const sessions::tab_restore::Window&>(*entry)
                       .tabs)) {
          return true;
        }
        break;
      case sessions::tab_restore::Type::GROUP:
        if (any_at(static_cast<const sessions::tab_restore::Group&>(*entry)
                       .tabs)) {
          return true;
        }
        break;
      case sessions::tab_restore::Type::SPLIT:
        if (any_at(static_cast<const sessions::tab_restore::Split&>(*entry)
                       .tabs)) {
          return true;
        }
        break;
    }
  }
  return false;
}

class KoanProfileSettingsBrowserTest : public InProcessBrowserTest {
 public:
  KoanProfileSettingsBrowserTest() {
    features_.InitAndEnableFeature(features::kKoanRealProfiles);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
    ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
    // (Arc's question before a Space's tabs reopen in another profile is
    // koan_profile_move_browsertest.cc's.)
    host()->GetPrefs()->SetBoolean(prefs::kAskBeforeProfileMove, false);
  }

 protected:
  Profile* host() { return browser()->GetProfile(); }
  TabStripModel* tabs() { return browser()->GetTabStripModel(); }
  KoanWorkspaceController* spaces() { return GetSpaces(browser()); }

  // Settings' New Profile, loaded; its folder in `dir`.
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

  // A new Space named `name` with the profile `dir`, shown.
  tab_groups::TabGroupId NewSpace(const std::u16string& name,
                                  const std::string& dir) {
    const size_t count = spaces()->GetSpaces().size();
    spaces()->CreateSpace(name, u"", {}, std::string(), dir);
    EXPECT_TRUE(WaitForSpaceCount(browser(), count + 1));
    return *spaces()->GetActiveSpace();
  }

  // A new tab in the active Space, loaded.
  content::WebContents* OpenTab(const GURL& url) {
    if (!ui_test_utils::NavigateToURLWithDisposition(
            browser(), url, WindowOpenDisposition::kNewForegroundTab,
            ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP)) {
      return nullptr;
    }
    return tabs()->GetActiveWebContents();
  }

  std::optional<SpaceProfileInfo> InfoOf(const std::string& dir) {
    for (SpaceProfileInfo& info : GetSpaceProfiles(host())) {
      if (info.id == dir) {
        return info;
      }
    }
    return std::nullopt;
  }

  GURL PageUrl() { return embedded_test_server()->GetURL("/title1.html"); }

 private:
  base::test::ScopedFeatureList features_;
};

// Arc's rule: a profile a Space uses can't be deleted. Settings lists the
// Space, moves it to another profile, and then the delete goes through.
IN_PROC_BROWSER_TEST_F(KoanProfileSettingsBrowserTest,
                       DeleteIsRefusedWhileASpaceUsesIt) {
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  const tab_groups::TabGroupId office = NewSpace(u"Office", dir);
  content::WebContents* tab = OpenTab(PageUrl());
  ASSERT_EQ(work, ProfileOf(tab));

  // Refused, and nothing changed: the Space, its tab, the profile.
  EXPECT_FALSE(DeleteSpaceProfile(host(), dir, base::DoNothing()));
  EXPECT_EQ(dir, spaces()->GetSpaceProfile(office));
  EXPECT_NE(TabStripModel::kNoTab, tabs()->GetIndexOfWebContents(tab));
  EXPECT_TRUE(real_profiles::FindProfile(dir));
  EXPECT_EQ(work, real_profiles::GetLoadedProfile(dir));

  // Settings lists the Space by name and id, and moves it to Default.
  std::optional<SpaceProfileInfo> info = InfoOf(dir);
  ASSERT_TRUE(info);
  ASSERT_EQ(std::vector<std::u16string>{u"Office"}, info->spaces);
  ASSERT_EQ(std::vector<std::string>{office.ToString()}, info->space_ids);
  EXPECT_FALSE(MoveSpaceToProfile(host(), office.ToString(), "Profile 99"));
  EXPECT_FALSE(
      MoveSpaceToProfile(host(), "not a Space", kDefaultSpaceProfileId));
  ASSERT_TRUE(
      MoveSpaceToProfile(host(), office.ToString(), kDefaultSpaceProfileId));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return spaces()->GetSpaceProfile(office).empty(); }));
  EXPECT_TRUE(InfoOf(dir)->spaces.empty());

  // Now it goes.
  base::test::TestFuture<void> deleted;
  ASSERT_TRUE(DeleteSpaceProfile(host(), dir, deleted.GetCallback()));
  ASSERT_TRUE(deleted.Wait());
  EXPECT_FALSE(real_profiles::FindProfile(dir));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return !g_browser_process->profile_manager()->GetProfileByPath(
        real_profiles::PathOf(dir));
  }));
}

// Default is no listed profile: never deleted, and Settings names it apart.
IN_PROC_BROWSER_TEST_F(KoanProfileSettingsBrowserTest, DefaultCantBeDeleted) {
  std::string dir;
  ASSERT_TRUE(Create(u"Work", &dir));
  EXPECT_FALSE(
      DeleteSpaceProfile(host(), kDefaultSpaceProfileId, base::DoNothing()));
  EXPECT_FALSE(DeleteSpaceProfile(host(), "", base::DoNothing()));
  EXPECT_FALSE(real_profiles::DeleteProfile(kDefaultSpaceProfileId));
  EXPECT_EQ(host(), SpaceProfileOf(host(), kDefaultSpaceProfileId));
  EXPECT_TRUE(g_browser_process->profile_manager()->GetProfileByPath(
      host()->GetPath()));
  for (const SpaceProfileInfo& info : GetSpaceProfiles(host())) {
    EXPECT_NE(kDefaultSpaceProfileId, info.id);
  }
}

// Delete takes the profile's data (its folder) and its tabs left in Koan's
// windows, and its closed tabs leave the host's Recently Closed (#781).
IN_PROC_BROWSER_TEST_F(KoanProfileSettingsBrowserTest,
                       DeleteRemovesItsDataAndRecentlyClosed) {
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  const tab_groups::TabGroupId office = NewSpace(u"Office", dir);
  sessions::TabRestoreService* closed =
      TabRestoreServiceFactory::GetForProfile(host());
  TabRestoreServiceLoadWaiter waiter(closed);
  closed->LoadTabsFromLastSession();
  waiter.Wait();

  // A closed tab of Work, and one of Default.
  const GURL work_page = embedded_test_server()->GetURL("/title2.html");
  content::WebContents* gone = OpenTab(work_page);
  ASSERT_EQ(work, ProfileOf(gone));
  tabs()->CloseWebContentsAt(tabs()->GetIndexOfWebContents(gone),
                             TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return HasClosedTab(*closed, work_page); }));
  spaces()->SwitchTo(spaces()->GetSpaces()[0].id);
  const GURL host_page = embedded_test_server()->GetURL("/title3.html");
  content::WebContents* kept = OpenTab(host_page);
  ASSERT_EQ(host(), ProfileOf(kept));
  tabs()->CloseWebContentsAt(tabs()->GetIndexOfWebContents(kept),
                             TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return HasClosedTab(*closed, host_page); }));

  // A tab of Work outside its Spaces: an Essential.
  spaces()->SwitchTo(office);
  content::WebContents* essential = OpenTab(PageUrl());
  ASSERT_EQ(work, ProfileOf(essential));
  tabs()->SetTabPinned(tabs()->GetIndexOfWebContents(essential), true);

  // Office moves to Default first (Arc's rule): its page reopens there.
  spaces()->SetSpaceProfile(office, std::string());
  const base::FilePath path = real_profiles::PathOf(dir);
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(base::DirectoryExists(path));
  }

  base::test::TestFuture<void> deleted;
  ASSERT_TRUE(DeleteSpaceProfile(host(), dir, deleted.GetCallback()));
  ASSERT_TRUE(deleted.Wait());
  // Its Essential went first, without asking; no tab of it is left.
  for (int i = 0; i < tabs()->count(); ++i) {
    EXPECT_NE(work, ProfileOf(tabs()->GetWebContentsAt(i)));
  }
  // Its closed tab left Recently Closed; Default's stayed.
  EXPECT_FALSE(HasClosedTab(*closed, work_page));
  EXPECT_TRUE(HasClosedTab(*closed, host_page));
  // Chromium deleted it, folder and all.
  EXPECT_TRUE(base::test::RunUntil([&] {
    base::ScopedAllowBlockingForTesting allow_blocking;
    return !g_browser_process->profile_manager()->GetProfileByPath(path) &&
           !base::DirectoryExists(path);
  }));
}

// Koan's own settings set in the host apply in a tab of a profile: Glance
// (its renderers' switch), close on back, the throbber, renaming tabs, the
// pinned close behaviour, the new tab page and the sad tab's shortcut are
// all read from the host's prefs, not the profile's defaults.
IN_PROC_BROWSER_TEST_F(KoanProfileSettingsBrowserTest,
                       HostKoanPrefsApplyInProfileTabs) {
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  NewSpace(u"Office", dir);
  content::WebContents* tab = OpenTab(PageUrl());
  ASSERT_EQ(work, ProfileOf(tab));

  PrefService* own = work->GetPrefs();
  PrefService* host_prefs = host()->GetPrefs();
  EXPECT_EQ(host_prefs, &KoanPrefsOf(tab->GetBrowserContext()));
  EXPECT_EQ(host_prefs, &KoanPrefsFor(*own));
  EXPECT_EQ(host_prefs, &KoanPrefsOf(host()));

  // Each setting the other way round from its default, in the host only.
  const bool glance = host_prefs->GetBoolean(prefs::kGlanceEnabled);
  host_prefs->SetBoolean(prefs::kGlanceEnabled, !glance);
  const bool close_on_back =
      host_prefs->GetBoolean(prefs::kCloseOnBackWithNoHistory);
  host_prefs->SetBoolean(prefs::kCloseOnBackWithNoHistory, !close_on_back);
  const bool throbber = host_prefs->GetBoolean(prefs::kHideTabThrobber);
  host_prefs->SetBoolean(prefs::kHideTabThrobber, !throbber);
  const bool rename = host_prefs->GetBoolean(prefs::kRenameTabs);
  host_prefs->SetBoolean(prefs::kRenameTabs, !rename);
  host_prefs->SetString(prefs::kPinnedTabCloseShortcutBehavior, "close");
  host_prefs->SetString(prefs::kNewTabPage, prefs::kNewTabPageChromium);
  host_prefs->SetBoolean(prefs::kPinnedTabRestoreToPinnedUrl, true);

  // The profile's own copy keeps its defaults...
  EXPECT_EQ(glance, own->GetBoolean(prefs::kGlanceEnabled));
  EXPECT_EQ(close_on_back, own->GetBoolean(prefs::kCloseOnBackWithNoHistory));
  // ...and every read through the tab is the host's.
  const PrefService& read = KoanPrefsOf(tab->GetBrowserContext());
  EXPECT_EQ(!glance, read.GetBoolean(prefs::kGlanceEnabled));
  EXPECT_EQ(!rename, read.GetBoolean(prefs::kRenameTabs));
  EXPECT_EQ("close", read.GetString(prefs::kPinnedTabCloseShortcutBehavior));
  EXPECT_TRUE(read.GetBoolean(prefs::kPinnedTabRestoreToPinnedUrl));
  EXPECT_EQ(!close_on_back, ShouldCloseTabOnBack(tab));
  EXPECT_EQ(!features::IsSidebarEnabled() || throbber,
            ShowsTabThrobber(tab->GetBrowserContext()));
  // The new tab page: the host chose Chromium's, so Koan's isn't shown.
  EXPECT_TRUE(GetNewTabPageURL(*own).is_empty());
  host_prefs->SetString(prefs::kNewTabPage, prefs::kNewTabPageKoan);
  EXPECT_EQ(GetNewTabPageURL(*host_prefs), GetNewTabPageURL(*own));
  // Glance: a renderer of the profile starts with the host's setting.
  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  AppendRendererSwitches(&command_line,
                         *tab->GetPrimaryMainFrame()->GetProcess());
  base::CommandLine host_line(base::CommandLine::NO_PROGRAM);
  content::WebContents* host_tab = tabs()->GetWebContentsAt(0);
  ASSERT_EQ(host(), ProfileOf(host_tab));
  AppendRendererSwitches(&host_line,
                         *host_tab->GetPrimaryMainFrame()->GetProcess());
  EXPECT_EQ(
      host_line.GetSwitchValueASCII(switches::kGlanceActivationMethod),
      command_line.GetSwitchValueASCII(switches::kGlanceActivationMethod));
  // The sad tab's shortcut: the host's shortcuts (an empty dict: Koan's).
  EXPECT_EQ(&host_prefs->GetDict(prefs::kShortcuts),
            &read.GetDict(prefs::kShortcuts));
}

// Koan's sections of chrome://settings in a settings page of a profile (its
// Addresses and cards, opened from Settings > Profiles) edit the host's
// settings; the page itself is the profile's.
IN_PROC_BROWSER_TEST_F(KoanProfileSettingsBrowserTest,
                       SettingsFromAProfileTabEditTheHost) {
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  NewSpace(u"Office", dir);
  content::WebContents* page = ShowSpaceProfilePage(
      host(), tabs()->GetActiveWebContents(), dir, SpaceProfilePage::kAutofill);
  ASSERT_TRUE(page);
  ASSERT_TRUE(content::WaitForLoadStop(page));
  EXPECT_EQ(work, ProfileOf(page));
  EXPECT_EQ(SpaceProfilePageURL(SpaceProfilePage::kAutofill),
            page->GetLastCommittedURL());

  const bool glance = host()->GetPrefs()->GetBoolean(prefs::kGlanceEnabled);
  EXPECT_EQ(true, content::EvalJs(
                      page, base::StringPrintf(R"(
      import('chrome://resources/js/cr.js').then(
          cr => cr.sendWithPromise('koanSetPref', '%s', %s)))",
                                               prefs::kGlanceEnabled,
                                               glance ? "false" : "true")));
  EXPECT_EQ(!glance, host()->GetPrefs()->GetBoolean(prefs::kGlanceEnabled));
  EXPECT_EQ(glance, work->GetPrefs()->GetBoolean(prefs::kGlanceEnabled));
  // And it lists the host's profiles, Work among them.
  EXPECT_EQ(dir, content::EvalJs(page, R"(
      import('chrome://resources/js/cr.js').then(
          cr => cr.sendWithPromise('koanGetProfiles')).then(
              list => list.profiles[0].id))"));
  // The page stays the profile's (no reopen into the host).
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(work, ProfileOf(page));
}

// Each profile has its own default search engine, set from Settings.
IN_PROC_BROWSER_TEST_F(KoanProfileSettingsBrowserTest,
                       SearchEngineIsPerProfile) {
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  TemplateURLService* work_engines =
      TemplateURLServiceFactory::GetForProfile(work);
  TemplateURLService* host_engines =
      TemplateURLServiceFactory::GetForProfile(host());
  search_test_utils::WaitForTemplateURLServiceToLoad(work_engines);
  search_test_utils::WaitForTemplateURLServiceToLoad(host_engines);

  std::optional<SpaceProfileSettings> settings =
      GetSpaceProfileSettings(host(), dir);
  ASSERT_TRUE(settings);
  ASSERT_GE(settings->search_engines.size(), 2u);
  // The default first.
  EXPECT_EQ(settings->search_engine, settings->search_engines[0].id);
  const std::string host_default =
      host_engines->GetDefaultSearchProvider()->sync_guid();
  const std::string other = settings->search_engines[1].id;
  ASSERT_NE(settings->search_engine, other);

  EXPECT_FALSE(SetSpaceProfileSearchEngine(host(), dir, "no such engine"));
  ASSERT_TRUE(SetSpaceProfileSearchEngine(host(), dir, other));
  EXPECT_EQ(other, work_engines->GetDefaultSearchProvider()->sync_guid());
  EXPECT_EQ(other, GetSpaceProfileSettings(host(), dir)->search_engine);
  // Default's stays.
  EXPECT_EQ(host_default,
            host_engines->GetDefaultSearchProvider()->sync_guid());
  EXPECT_EQ(
      host_default,
      GetSpaceProfileSettings(host(), kDefaultSpaceProfileId)->search_engine);
}

// Each profile has its own downloads folder, set from Settings.
IN_PROC_BROWSER_TEST_F(KoanProfileSettingsBrowserTest,
                       DownloadFolderIsPerProfile) {
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  // (Made and deleted on this thread.)
  base::ScopedAllowBlockingForTesting allow_blocking;
  base::ScopedTempDir folder;
  ASSERT_TRUE(folder.CreateUniqueTempDir());
  const base::FilePath host_folder =
      DownloadPrefs::FromBrowserContext(host())->DownloadPath();
  ASSERT_NE(host_folder, folder.GetPath());

  ASSERT_TRUE(SetSpaceProfileDownloadFolder(host(), dir, folder.GetPath()));
  EXPECT_EQ(folder.GetPath(),
            DownloadPrefs::FromBrowserContext(work)->DownloadPath());
  EXPECT_EQ(folder.GetPath(),
            GetSpaceProfileSettings(host(), dir)->download_folder);
  EXPECT_EQ(host_folder,
            DownloadPrefs::FromBrowserContext(host())->DownloadPath());
  EXPECT_FALSE(
      SetSpaceProfileDownloadFolder(host(), "Profile 99", folder.GetPath()));
}

// A downloads folder changed in the profile's own chrome://settings
// (Chromium's Downloads section sets the pref) shows in Settings > Profiles
// at once (#816), and the watch ends with the profile.
IN_PROC_BROWSER_TEST_F(KoanProfileSettingsBrowserTest,
                       DownloadFolderChangedInItsSettingsShowsLive) {
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  // (Made and deleted on this thread.)
  base::ScopedAllowBlockingForTesting allow_blocking;
  base::ScopedTempDir folder;
  ASSERT_TRUE(folder.CreateUniqueTempDir());
  content::WebContents* page = OpenTab(GURL(chrome::kChromeUISettingsURL));
  ASSERT_TRUE(page);
  ASSERT_EQ(host(), ProfileOf(page));

  // Profiles as shown, then a promise of a refresh with the new folder.
  ASSERT_EQ(true, content::EvalJs(
                      page, content::JsReplace(
                                R"(
      import('chrome://resources/js/cr.js').then(cr => {
        window.koanTestFolder = new Promise(resolve => {
          cr.addWebUiListener('koan-profiles-changed', list => {
            const row = list.profiles.find(p => p.id === $1);
            if (row && row.settings.downloadFolder === $2) {
              resolve(true);
            }
          });
        });
        return cr.sendWithPromise('koanGetProfiles');
      }).then(list => list.profiles.some(p => p.id === $1)))",
                                dir, folder.GetPath().LossyDisplayName())));
  // As Chromium's Downloads section does (settings::DownloadsHandler).
  work->GetPrefs()->SetFilePath(::prefs::kDownloadDefaultDirectory,
                                folder.GetPath());
  EXPECT_EQ(true, content::EvalJs(page, "window.koanTestFolder"));

  // The profile goes (no Space uses it); the page keeps working.
  base::test::TestFuture<void> deleted;
  ASSERT_TRUE(DeleteSpaceProfile(host(), dir, deleted.GetCallback()));
  ASSERT_TRUE(deleted.Wait());
  const base::FilePath path = real_profiles::PathOf(dir);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !g_browser_process->profile_manager()->GetProfileByPath(path);
  }));
  EXPECT_EQ(false, content::EvalJs(page, content::JsReplace(R"(
      import('chrome://resources/js/cr.js').then(
          cr => cr.sendWithPromise('koanGetProfiles')).then(
              list => list.profiles.some(p => p.id === $1)))",
                                                            dir)));
}

// View Source and DevTools follow the active tab's profile's
// DeveloperToolsAvailability policy (#812, the browser_actions.cc patch for
// View Source; DevTools take the page's profile upstream), not the window's.
IN_PROC_BROWSER_TEST_F(KoanProfileSettingsBrowserTest,
                       DevToolsPolicyIsTheTabsProfiles) {
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  // Work's policy blocks them; the host's allows them.
  work->GetPrefs()->SetInteger(
      ::prefs::kDevToolsAvailability,
      static_cast<int>(policy::DeveloperToolsAvailability::kDisallowed));
  host()->GetPrefs()->SetInteger(
      ::prefs::kDevToolsAvailability,
      static_cast<int>(policy::DeveloperToolsAvailability::kAllowed));
  const auto view_source_tabs = [&] {
    int count = 0;
    for (int i = 0; i < tabs()->count(); ++i) {
      if (tabs()->GetWebContentsAt(i)->GetVisibleURL().SchemeIs(
              content::kViewSourceScheme)) {
        ++count;
      }
    }
    return count;
  };

  const tab_groups::TabGroupId office = NewSpace(u"Office", dir);
  content::WebContents* work_tab = OpenTab(PageUrl());
  ASSERT_EQ(work, ProfileOf(work_tab));
  chrome::ExecuteCommand(browser(), IDC_VIEW_SOURCE);
  chrome::ExecuteCommand(browser(), IDC_DEV_TOOLS);
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(0, view_source_tabs());
  EXPECT_FALSE(content::DevToolsAgentHost::IsDebuggerAttached(work_tab));

  // A tab of the host, in the same window: both work.
  spaces()->SwitchTo(spaces()->GetSpaces()[0].id);
  content::WebContents* host_tab = OpenTab(PageUrl());
  ASSERT_EQ(host(), ProfileOf(host_tab));
  chrome::ExecuteCommand(browser(), IDC_VIEW_SOURCE);
  EXPECT_TRUE(base::test::RunUntil([&] { return view_source_tabs() == 1; }));
  ASSERT_TRUE(content::WaitForLoadStop(tabs()->GetActiveWebContents()));
  EXPECT_EQ(host(), ProfileOf(tabs()->GetActiveWebContents()));
  tabs()->ActivateTabAt(tabs()->GetIndexOfWebContents(host_tab));
  chrome::ExecuteCommand(browser(), IDC_DEV_TOOLS);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return content::DevToolsAgentHost::IsDebuggerAttached(host_tab);
  }));

  // The other way round: Work allows them, the window's profile doesn't.
  work->GetPrefs()->SetInteger(
      ::prefs::kDevToolsAvailability,
      static_cast<int>(policy::DeveloperToolsAvailability::kAllowed));
  host()->GetPrefs()->SetInteger(
      ::prefs::kDevToolsAvailability,
      static_cast<int>(policy::DeveloperToolsAvailability::kDisallowed));
  // (A new tab: the first one shows the policy's dialog.)
  spaces()->SwitchTo(office);
  ASSERT_EQ(work, ProfileOf(OpenTab(PageUrl())));
  chrome::ExecuteCommand(browser(), IDC_VIEW_SOURCE);
  EXPECT_TRUE(base::test::RunUntil([&] { return view_source_tabs() == 2; }));
  ASSERT_TRUE(content::WaitForLoadStop(tabs()->GetActiveWebContents()));
  EXPECT_EQ(work, ProfileOf(tabs()->GetActiveWebContents()));
}

// Clear Cache (chrome::ClearCache()) on a tab of a profile clears that
// profile's cache, not the window's.
IN_PROC_BROWSER_TEST_F(KoanProfileSettingsBrowserTest,
                       ClearCacheOnAProfileTabClearsIt) {
  std::string dir;
  Profile* work = Create(u"Work", &dir);
  ASSERT_TRUE(work);
  NewSpace(u"Office", dir);
  content::WebContents* tab = OpenTab(PageUrl());
  ASSERT_EQ(work, ProfileOf(tab));
  ASSERT_EQ(tab, tabs()->GetActiveWebContents());

  content::BrowsingDataRemover* work_remover = work->GetBrowsingDataRemover();
  content::BrowsingDataRemover* host_remover = host()->GetBrowsingDataRemover();
  const uint64_t host_mask = host_remover->GetLastUsedRemovalMaskForTesting();
  chrome::ClearCache(browser());
  EXPECT_TRUE(base::test::RunUntil([&] {
    return work_remover->GetLastUsedRemovalMaskForTesting() ==
           content::BrowsingDataRemover::DATA_TYPE_CACHE;
  }));
  EXPECT_EQ(host_mask, host_remover->GetLastUsedRemovalMaskForTesting());
}

// With the flag off nothing of it runs: Koan's settings are each profile's
// own as before, Settings shows no per-profile rows, and nothing moves.
class KoanProfileSettingsFlagOffBrowserTest : public InProcessBrowserTest {
 public:
  KoanProfileSettingsFlagOffBrowserTest() {
    features_.InitAndDisableFeature(features::kKoanRealProfiles);
  }

 private:
  base::test::ScopedFeatureList features_;
};

IN_PROC_BROWSER_TEST_F(KoanProfileSettingsFlagOffBrowserTest, NothingChanges) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  Profile* host = browser()->GetProfile();
  EXPECT_EQ(host->GetPrefs(), &KoanPrefsOf(host));
  EXPECT_EQ(host->GetPrefs(), &KoanPrefsFor(*host->GetPrefs()));
  EXPECT_FALSE(SpaceProfileOf(host, kDefaultSpaceProfileId));
  EXPECT_FALSE(GetSpaceProfileSettings(host, kDefaultSpaceProfileId));
  EXPECT_FALSE(SetSpaceProfileDownloadFolder(host, kDefaultSpaceProfileId,
                                             base::FilePath()));
  EXPECT_FALSE(ShowSpaceProfilePage(host, nullptr, kDefaultSpaceProfileId,
                                    SpaceProfilePage::kExtensions));
  const tab_groups::TabGroupId space = GetSpaces(browser())->GetSpaces()[0].id;
  EXPECT_FALSE(
      MoveSpaceToProfile(host, space.ToString(), kDefaultSpaceProfileId));
  // Clear Cache is the window's profile's, as upstream.
  chrome::ClearCache(browser());
  EXPECT_TRUE(base::test::RunUntil([&] {
    return host->GetBrowsingDataRemover()->GetLastUsedRemovalMaskForTesting() ==
           content::BrowsingDataRemover::DATA_TYPE_CACHE;
  }));
}

}  // namespace

}  // namespace koan
