// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// The window's own UI follows the active Space's real profile (#755, tracker
// #742, .agent/notes/upstream/real-profiles.md, step 3): with
// features::kKoanRealProfiles on, the URL bar suggests, searches and offers
// Switch to Tab from the Space's profile only, the downloads bubble lists
// that profile's downloads and the window's extension side-panel entries are
// its extensions'. A Space switch flips them; a deleted profile hands the
// window back to the host. Off, everything stays the window's.

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/files/scoped_temp_dir.h"
#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "base/time/time.h"
#include "chrome/browser/autocomplete/chrome_autocomplete_scheme_classifier.h"
#include "chrome/browser/autocomplete/shortcuts_backend_factory.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/download/bubble/download_bubble_ui_controller.h"
#include "chrome/browser/download/bubble/download_bubble_update_service_factory.h"
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/history/top_sites_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/extensions/extension_side_panel_manager.h"
#include "chrome/browser/ui/location_bar/location_bar.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/navigator/browser_navigator_params_utils.h"
#include "chrome/browser/ui/omnibox/chrome_omnibox_client.h"
#include "chrome/browser/ui/omnibox/omnibox_controller.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/download/bubble/download_toolbar_ui_controller.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/test/bookmark_test_helpers.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/top_sites.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/omnibox/browser/autocomplete_controller.h"
#include "components/omnibox/browser/autocomplete_input.h"
#include "components/omnibox/browser/autocomplete_match.h"
#include "components/omnibox/browser/autocomplete_match_type.h"
#include "components/omnibox/browser/autocomplete_provider_client.h"
#include "components/omnibox/browser/autocomplete_result.h"
#include "components/omnibox/browser/shortcuts_backend.h"
#include "components/omnibox/browser/tab_matcher.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_data.h"
#include "components/search_engines/template_url_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/download_item_utils.h"
#include "content/public/browser/download_manager.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/download_test_observer.h"
#include "extensions/common/extension.h"
#include "extensions/test/test_extension_dir.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_active_profile_controller.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_space_containers.h"
#include "koan/browser/ui/views/koan_space_profiles.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "third_party/metrics_proto/omnibox_event.pb.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace koan {

namespace {

Profile* ProfileOf(content::WebContents* contents) {
  return contents ? Profile::FromBrowserContext(contents->GetBrowserContext())
                  : nullptr;
}

// An extension with a side panel of its own (chrome.sidePanel).
constexpr char kSidePanelManifest[] = R"({
  "name": "Profile panel",
  "version": "1",
  "manifest_version": 3,
  "permissions": ["sidePanel"],
  "side_panel": {"default_path": "panel.html"}
})";

class KoanActiveProfileBrowserTest : public InProcessBrowserTest {
 public:
  KoanActiveProfileBrowserTest() {
    features_.InitAndEnableFeature(features::kKoanRealProfiles);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(embedded_test_server()->Start());
    ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
    spaces_ = GetSpaces(browser());
    ASSERT_TRUE(spaces_);
    default_space_ = spaces_->GetSpaces()[0].id;
    const std::optional<std::string> dir = CreateSpaceProfile(host(), u"Work");
    ASSERT_TRUE(dir);
    work_dir_ = *dir;
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return real_profiles::GetLoadedProfile(work_dir_) != nullptr; }));
    work_ = real_profiles::GetLoadedProfile(work_dir_);
    spaces_->CreateSpace(u"Office", u"", {}, std::string(), work_dir_);
    ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
    office_ = *spaces_->GetActiveSpace();
    ASSERT_NE(office_, default_space_);
    for (Profile* profile : {host(), work()}) {
      ui_test_utils::WaitForHistoryToLoad(HistoryServiceFactory::GetForProfile(
          profile, ServiceAccessType::EXPLICIT_ACCESS));
      bookmarks::test::WaitForBookmarkModelToLoad(
          BookmarkModelFactory::GetForBrowserContext(profile));
      WaitForSearchEngines(profile);
    }
  }

  void TearDownOnMainThread() override {
    spaces_ = nullptr;
    work_ = nullptr;
    InProcessBrowserTest::TearDownOnMainThread();
  }

 protected:
  Profile* host() { return browser()->GetProfile(); }
  Profile* work() { return work_; }
  TabStripModel* tabs() { return browser()->GetTabStripModel(); }

  static void WaitForSearchEngines(Profile* profile) {
    TemplateURLService* service =
        TemplateURLServiceFactory::GetForProfile(profile);
    service->Load();
    ASSERT_TRUE(base::test::RunUntil([&] { return service->loaded(); }));
  }

  OmniboxController* omnibox() {
    return BrowserWindow::FromBrowser(browser())
        ->GetLocationBar()
        ->GetOmniboxController();
  }

  // The profile the URL bar's client was made for.
  Profile* OmniboxProfile() {
    return static_cast<ChromeOmniboxClient*>(omnibox()->client())->profile();
  }

  AutocompleteProviderClient* ProviderClient() {
    return omnibox()->autocomplete_controller()->autocomplete_provider_client();
  }

  // Opens `url` in a new foreground tab of the active Space, typed (so the
  // URL bar's in-memory history has it at once).
  content::WebContents* OpenTyped(const GURL& url) {
    NavigateParams params(browser(), url, ui::PAGE_TRANSITION_TYPED);
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
    ui_test_utils::NavigateToURL(&params);
    return params.navigated_or_inserted_contents;
  }

  // The URL bar's result for `text`. (Not WaitForAutocompleteDone(): it
  // listens to the window's profile's AutocompleteControllerEmitter, and a
  // Space's profile's controller tells its own.)
  const AutocompleteResult& Complete(const std::u16string& text) {
    AutocompleteController* controller = omnibox()->autocomplete_controller();
    controller->Start(AutocompleteInput(
        text, metrics::OmniboxEventProto::OTHER,
        ChromeAutocompleteSchemeClassifier(OmniboxProfile())));
    EXPECT_TRUE(base::test::RunUntil([&] { return controller->done(); }));
    return controller->result();
  }

  // Whether the URL bar, given `text`, suggests a page on `host`.
  bool Suggests(const std::u16string& text, const std::string& page_host) {
    for (const AutocompleteMatch& match : Complete(text)) {
      if (match.destination_url.host() == page_host) {
        return true;
      }
    }
    return false;
  }

  // Suggests(), after the history providers have had the time to see the
  // visit.
  bool EventuallySuggests(const std::u16string& text,
                          const std::string& page_host) {
    for (int attempt = 0; attempt < 50; ++attempt) {
      if (Suggests(text, page_host)) {
        return true;
      }
      base::RunLoop run_loop;
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE, run_loop.QuitClosure(), base::Milliseconds(100));
      run_loop.Run();
    }
    return false;
  }

  GURL PageOn(const std::string& page_host,
              const std::string& path = "/title1.html") {
    return embedded_test_server()->GetURL(page_host, path);
  }

  // A search engine named `keyword`, made `profile`'s default.
  void SetDefaultSearch(Profile* profile, const std::string& keyword) {
    TemplateURLService* service =
        TemplateURLServiceFactory::GetForProfile(profile);
    TemplateURLData data;
    data.SetShortName(base::UTF8ToUTF16(keyword));
    data.SetKeyword(base::UTF8ToUTF16(keyword));
    data.SetURL("https://" + keyword + ".test/search?q={searchTerms}");
    TemplateURL* engine = service->Add(std::make_unique<TemplateURL>(data));
    ASSERT_TRUE(engine);
    service->SetUserSelectedDefaultSearchProvider(engine);
  }

  // The host of the URL bar's default match for a query.
  std::string SearchHost() {
    const AutocompleteResult& result = Complete(u"koan profiles");
    const AutocompleteMatch* match = result.default_match();
    return match ? std::string(match->destination_url.host()) : std::string();
  }

  DownloadBubbleUIController* Bubble() {
    DownloadToolbarUIController* toolbar =
        DownloadToolbarUIController::From(browser());
    return toolbar ? toolbar->bubble_controller() : nullptr;
  }

  KoanActiveProfileController* ActiveProfile() {
    return KoanBrowserViewController::From(
               BrowserView::GetBrowserViewForBrowser(browser()))
        ->active_profile();
  }

  // Downloads into a scratch folder, without asking where.
  void DownloadToScratch(Profile* profile) {
    profile->GetPrefs()->SetFilePath(::prefs::kDownloadDefaultDirectory,
                                     downloads_.GetPath());
    profile->GetPrefs()->SetBoolean(::prefs::kPromptForDownload, false);
  }

  // Downloads a page as `name` from the active tab (a link with a download
  // attribute, clicked) and waits for it to finish.
  void DownloadInActiveTab(Profile* profile, const std::string& name) {
    content::WebContents* tab = tabs()->GetActiveWebContents();
    ASSERT_EQ(profile, ProfileOf(tab));
    content::DownloadTestObserverTerminal finished(
        profile->GetDownloadManager(), 1,
        content::DownloadTestObserver::ON_DANGEROUS_DOWNLOAD_ACCEPT);
    ASSERT_TRUE(content::ExecJs(
        tab,
        "const a = document.createElement('a');"
        "a.href = '/title2.html'; a.download = '" +
            name + "'; document.body.appendChild(a); a.click();"));
    finished.WaitForFinished();
  }

  size_t BubbleRows() { return Bubble()->GetMainView().size(); }

  raw_ptr<KoanWorkspaceController> spaces_ = nullptr;
  tab_groups::TabGroupId default_space_ = tab_groups::TabGroupId::CreateEmpty();
  tab_groups::TabGroupId office_ = tab_groups::TabGroupId::CreateEmpty();
  std::string work_dir_;
  base::ScopedTempDir downloads_;

 private:
  base::test::ScopedFeatureList features_;
  raw_ptr<Profile> work_ = nullptr;
};

}  // namespace

// The URL bar's client and every store its providers read are the active
// Space's profile's, and a Space switch flips them.
IN_PROC_BROWSER_TEST_F(KoanActiveProfileBrowserTest,
                       UrlBarIsTheActiveSpacesProfiles) {
  ASSERT_EQ(office_, spaces_->GetActiveSpace());
  // The Office Space shows its empty tab, which is the window's (#750).
  EXPECT_EQ(host(), ProfileOf(tabs()->GetActiveWebContents()));
  EXPECT_EQ(work(), ActiveProfileOf(browser()));
  EXPECT_EQ(work(), ActiveProfile()->profile());
  EXPECT_EQ(work(), OmniboxProfile());
  AutocompleteProviderClient* client = ProviderClient();
  EXPECT_EQ(HistoryServiceFactory::GetForProfile(
                work(), ServiceAccessType::EXPLICIT_ACCESS),
            client->GetHistoryService());
  EXPECT_EQ(BookmarkModelFactory::GetForBrowserContext(work()),
            client->GetBookmarkModel());
  EXPECT_EQ(TemplateURLServiceFactory::GetForProfile(work()),
            client->GetTemplateURLService());
  EXPECT_EQ(TopSitesFactory::GetForProfile(work()), client->GetTopSites());
  EXPECT_EQ(ShortcutsBackendFactory::GetForProfile(work()),
            client->GetShortcutsBackend());

  spaces_->SwitchTo(default_space_);
  EXPECT_EQ(host(), OmniboxProfile());
  client = ProviderClient();
  EXPECT_EQ(HistoryServiceFactory::GetForProfile(
                host(), ServiceAccessType::EXPLICIT_ACCESS),
            client->GetHistoryService());
  EXPECT_EQ(TemplateURLServiceFactory::GetForProfile(host()),
            client->GetTemplateURLService());

  // Back: the Work client made the first time is used again.
  spaces_->SwitchTo(office_);
  EXPECT_EQ(work(), OmniboxProfile());
}

// History: a page visited in Work is suggested in Work's Space only, and one
// visited in the Default Space in the Default Space only.
IN_PROC_BROWSER_TEST_F(KoanActiveProfileBrowserTest,
                       HistorySuggestionsNeverCrossProfiles) {
  ASSERT_TRUE(OpenTyped(PageOn("work.example")));
  EXPECT_EQ(work(), ProfileOf(tabs()->GetActiveWebContents()));
  spaces_->SwitchTo(default_space_);
  ASSERT_TRUE(OpenTyped(PageOn("home.example")));
  EXPECT_EQ(host(), ProfileOf(tabs()->GetActiveWebContents()));

  EXPECT_TRUE(EventuallySuggests(u"home.ex", "home.example"));
  EXPECT_FALSE(Suggests(u"work.ex", "work.example"));

  spaces_->SwitchTo(office_);
  EXPECT_TRUE(EventuallySuggests(u"work.ex", "work.example"));
  EXPECT_FALSE(Suggests(u"home.ex", "home.example"));
}

// Bookmarks and shortcuts (what was picked in the URL bar before) come from
// the Space's profile's own stores.
IN_PROC_BROWSER_TEST_F(KoanActiveProfileBrowserTest,
                       BookmarksAndShortcutsStayInTheirProfile) {
  BookmarkModelFactory::GetForBrowserContext(host())->AddURL(
      BookmarkModelFactory::GetForBrowserContext(host())->bookmark_bar_node(),
      0, u"Payroll portal", GURL("https://payroll.test/"));
  BookmarkModelFactory::GetForBrowserContext(work())->AddURL(
      BookmarkModelFactory::GetForBrowserContext(work())->bookmark_bar_node(),
      0, u"Roadmap board", GURL("https://roadmap.test/"));
  for (auto [profile, url] :
       {std::pair{host(), GURL("https://hostshortcut.test/")},
        std::pair{work(), GURL("https://workshortcut.test/")}}) {
    scoped_refptr<ShortcutsBackend> backend =
        ShortcutsBackendFactory::GetForProfile(profile);
    ASSERT_TRUE(backend);
    ASSERT_TRUE(base::test::RunUntil([&] { return backend->initialized(); }));
    AutocompleteMatch match(nullptr, 1000, true,
                            omnibox::AutocompleteMatchType::kHistoryUrl);
    match.destination_url = url;
    match.contents = base::UTF8ToUTF16(url.spec());
    match.contents_class = {{0, ACMatchClassification::URL}};
    match.description = u"Picked before";
    match.description_class = {{0, ACMatchClassification::NONE}};
    backend->AddOrUpdateShortcut(u"picked", match);
  }

  ASSERT_EQ(office_, spaces_->GetActiveSpace());
  EXPECT_TRUE(Suggests(u"roadmap", "roadmap.test"));
  EXPECT_FALSE(Suggests(u"payroll", "payroll.test"));
  EXPECT_TRUE(EventuallySuggests(u"picked", "workshortcut.test"));
  EXPECT_FALSE(Suggests(u"picked", "hostshortcut.test"));

  spaces_->SwitchTo(default_space_);
  EXPECT_TRUE(Suggests(u"payroll", "payroll.test"));
  EXPECT_FALSE(Suggests(u"roadmap", "roadmap.test"));
  EXPECT_TRUE(EventuallySuggests(u"picked", "hostshortcut.test"));
  EXPECT_FALSE(Suggests(u"picked", "workshortcut.test"));
}

// Each profile's own default search engine searches in its Spaces.
IN_PROC_BROWSER_TEST_F(KoanActiveProfileBrowserTest,
                       SearchesWithTheSpacesProfilesEngine) {
  ASSERT_NO_FATAL_FAILURE(SetDefaultSearch(host(), "homesearch"));
  ASSERT_NO_FATAL_FAILURE(SetDefaultSearch(work(), "worksearch"));
  ASSERT_EQ(office_, spaces_->GetActiveSpace());
  EXPECT_EQ("worksearch.test", SearchHost());
  spaces_->SwitchTo(default_space_);
  EXPECT_EQ("homesearch.test", SearchHost());
  spaces_->SwitchTo(office_);
  EXPECT_EQ("worksearch.test", SearchHost());
}

// Switch to Tab, the open-tab rows and the tabs search see the Space's
// profile's tabs only; so does Navigate()'s lookup with no navigating window
// (#747's review).
IN_PROC_BROWSER_TEST_F(KoanActiveProfileBrowserTest,
                       SwitchToTabStaysInProfile) {
  const GURL work_page = PageOn("work.example");
  const GURL home_page = PageOn("home.example");
  // Each behind another tab of its Space: the matcher leaves out the active
  // tab.
  ASSERT_TRUE(OpenTyped(work_page));
  ASSERT_TRUE(OpenTyped(PageOn("other.example")));
  spaces_->SwitchTo(default_space_);
  ASSERT_TRUE(OpenTyped(home_page));
  ASSERT_TRUE(OpenTyped(PageOn("other.example")));

  EXPECT_TRUE(
      ProviderClient()->GetTabMatcher().IsTabOpenWithURL(home_page, nullptr));
  EXPECT_FALSE(
      ProviderClient()->GetTabMatcher().IsTabOpenWithURL(work_page, nullptr));
  spaces_->SwitchTo(office_);
  EXPECT_TRUE(
      ProviderClient()->GetTabMatcher().IsTabOpenWithURL(work_page, nullptr));
  EXPECT_FALSE(
      ProviderClient()->GetTabMatcher().IsTabOpenWithURL(home_page, nullptr));
  for (const TabMatcher::TabWrapper& tab :
       ProviderClient()->GetTabMatcher().GetOpenTabs(nullptr)) {
    EXPECT_NE(home_page, tab.url);
  }

  // No navigating window: the Space of the window looked in decides.
  NavigateParams params(host(), home_page, ui::PAGE_TRANSITION_TYPED);
  params.disposition = WindowOpenDisposition::kSwitchToTab;
  ASSERT_EQ(nullptr, params.browser);
  EXPECT_EQ(-1, GetIndexAndBrowserOfMatchingTab(host(), params).second);
  spaces_->SwitchTo(default_space_);
  EXPECT_NE(-1, GetIndexAndBrowserOfMatchingTab(host(), params).second);
}

// A download started in Work shows in the bubble while a Work Space is
// shown, and one started in the Default Space while it is.
IN_PROC_BROWSER_TEST_F(KoanActiveProfileBrowserTest,
                       DownloadsShowInTheirProfilesBubble) {
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(downloads_.CreateUniqueTempDir());
  }
  DownloadToScratch(host());
  DownloadToScratch(work());
  ASSERT_TRUE(Bubble());

  ASSERT_TRUE(OpenTyped(PageOn("work.example")));
  ASSERT_NO_FATAL_FAILURE(DownloadInActiveTab(work(), "work.txt"));
  EXPECT_EQ(DownloadBubbleUpdateServiceFactory::GetForProfile(work()),
            Bubble()->update_service());
  EXPECT_TRUE(base::test::RunUntil([&] { return BubbleRows() == 1u; }));

  spaces_->SwitchTo(default_space_);
  EXPECT_EQ(DownloadBubbleUpdateServiceFactory::GetForProfile(host()),
            Bubble()->update_service());
  EXPECT_EQ(0u, BubbleRows());
  ASSERT_TRUE(OpenTyped(PageOn("home.example")));
  ASSERT_NO_FATAL_FAILURE(DownloadInActiveTab(host(), "home.txt"));
  EXPECT_TRUE(base::test::RunUntil([&] { return BubbleRows() == 1u; }));

  // Each profile's list has its own download only.
  spaces_->SwitchTo(office_);
  EXPECT_EQ(1u, BubbleRows());
  for (const auto& model : Bubble()->GetMainView()) {
    EXPECT_EQ(work(), Profile::FromBrowserContext(
                          content::DownloadItemUtils::GetBrowserContext(
                              model->GetDownloadItem())));
  }
  base::ScopedAllowBlockingForTesting allow_blocking;
  EXPECT_TRUE(downloads_.Delete());
}

// The window's extension side-panel entries are those of the active
// Space's profile's extensions.
IN_PROC_BROWSER_TEST_F(KoanActiveProfileBrowserTest,
                       SidePanelEntriesAreTheSpacesProfiles) {
  extensions::TestExtensionDir dir;
  dir.WriteManifest(kSidePanelManifest);
  dir.WriteFile(FILE_PATH_LITERAL("panel.html"), "<p>Panel</p>");
  scoped_refptr<const extensions::Extension> extension =
      extensions::ChromeTestExtensionLoader(work()).LoadExtension(
          dir.UnpackedPath());
  ASSERT_TRUE(extension);
  extensions::ExtensionSidePanelManager* side_panel =
      extensions::ExtensionSidePanelManager::From(browser());
  ASSERT_TRUE(side_panel);

  ASSERT_EQ(office_, spaces_->GetActiveSpace());
  EXPECT_TRUE(side_panel->GetExtensionCoordinatorForTesting(extension->id()));
  spaces_->SwitchTo(default_space_);
  EXPECT_FALSE(side_panel->GetExtensionCoordinatorForTesting(extension->id()));
  spaces_->SwitchTo(office_);
  EXPECT_TRUE(side_panel->GetExtensionCoordinatorForTesting(extension->id()));
}

// Moving the shown profile's Space to Default and deleting the profile (Arc's
// rule, #759: a Space's profile can't be deleted) hands everything back to
// the host before the profile's services go.
IN_PROC_BROWSER_TEST_F(KoanActiveProfileBrowserTest,
                       DeletingTheShownProfileGoesBackToTheHost) {
  ASSERT_EQ(work(), OmniboxProfile());
  // Both clients made: the host's kept while Work's shows.
  spaces_->SwitchTo(default_space_);
  spaces_->SwitchTo(office_);
  ASSERT_EQ(work(), OmniboxProfile());

  EXPECT_FALSE(DeleteSpaceProfile(host(), work_dir_, base::DoNothing()));
  spaces_->SetSpaceProfile(office_, std::string(),
                           KoanWorkspaceController::SpaceTabs::kKeep);
  base::test::TestFuture<void> deleted;
  ASSERT_TRUE(DeleteSpaceProfile(host(), work_dir_, deleted.GetCallback()));
  ASSERT_TRUE(deleted.Wait());
  // Its Space is Default's now (the Spaces' update is posted).
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return ActiveProfile()->profile() == host(); }));
  EXPECT_EQ(host(), OmniboxProfile());
  EXPECT_EQ(DownloadBubbleUpdateServiceFactory::GetForProfile(host()),
            Bubble()->update_service());
  const base::FilePath path = real_profiles::PathOf(work_dir_);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return !g_browser_process->profile_manager()->GetProfileByPath(path);
  }));
  // The URL bar still runs, on the host's stores.
  ASSERT_TRUE(OpenTyped(PageOn("home.example")));
  EXPECT_TRUE(EventuallySuggests(u"home.ex", "home.example"));
}

class KoanActiveProfileFlagOffBrowserTest : public InProcessBrowserTest {
 public:
  KoanActiveProfileFlagOffBrowserTest() {
    features_.InitAndDisableFeature(features::kKoanRealProfiles);
  }

 private:
  base::test::ScopedFeatureList features_;
};

// Off, the URL bar, the downloads bubble and the side panel stay the
// window's in every Space.
IN_PROC_BROWSER_TEST_F(KoanActiveProfileFlagOffBrowserTest,
                       EverythingStaysTheWindows) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  KoanWorkspaceController* spaces = GetSpaces(browser());
  ASSERT_TRUE(spaces);
  spaces->CreateSpace(u"Second", u"", {});
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  Profile* profile = browser()->GetProfile();
  EXPECT_EQ(profile, ActiveProfileOf(browser()));
  OmniboxController* omnibox = BrowserWindow::FromBrowser(browser())
                                   ->GetLocationBar()
                                   ->GetOmniboxController();
  EXPECT_EQ(profile,
            static_cast<ChromeOmniboxClient*>(omnibox->client())->profile());
  DownloadToolbarUIController* toolbar =
      DownloadToolbarUIController::From(browser());
  ASSERT_TRUE(toolbar);
  EXPECT_EQ(DownloadBubbleUpdateServiceFactory::GetForProfile(profile),
            toolbar->bubble_controller()->update_service());
  EXPECT_EQ(profile, KoanBrowserViewController::From(
                         BrowserView::GetBrowserViewForBrowser(browser()))
                         ->active_profile()
                         ->profile());
}

}  // namespace koan
