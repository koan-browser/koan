// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// The migration of the user's containers to real profiles (#757, tracker
// #742, .agent/notes/upstream/real-profiles.md "Migration"): a "User Data"
// made with features::kKoanRealProfiles off, with two containers holding
// cookies, Local Storage, IndexedDB, session storage, a service worker,
// history, an extension on in one and off in the other (with its
// chrome.storage), Spaces, an Essential and open tabs, is started with the
// flag on. Each container becomes a profile with all of it, the host keeps
// none of it, and the host's passwords, autofill and bookmarks are copied
// into each. A second start changes nothing; a start killed between the
// moves resumes; a failed move rolls everything back. PRE_ tests run in a
// browser that is then closed, and the next one on the same "User Data".

#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/auto_reset.h"
#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/path_service.h"
#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "base/time/time.h"
#include "chrome/browser/autofill/personal_data_manager_factory.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/password_manager/factories/profile_password_store_factory.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/autofill/core/browser/data_manager/addresses/address_data_manager.h"
#include "components/autofill/core/browser/data_manager/personal_data_manager.h"
#include "components/autofill/core/browser/data_manager/personal_data_manager_test_util.h"
#include "components/autofill/core/browser/data_model/addresses/autofill_profile.h"
#include "components/autofill/core/browser/test_utils/autofill_test_util.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/test/bookmark_test_helpers.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/password_manager/core/browser/password_form.h"
#include "components/password_manager/core/browser/password_store/password_store_interface.h"
#include "components/password_manager/core/browser/password_store/password_store_results_observer.h"
#include "components/password_manager/core/browser/password_store/stored_credential.h"
#include "components/password_manager/core/browser/password_string.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "extensions/browser/api/storage/storage_area_namespace.h"
#include "extensions/browser/api/storage/storage_frontend.h"
#include "extensions/browser/crx_installer.h"
#include "extensions/browser/extension_creator.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/test_extension_registry_observer.h"
#include "extensions/common/extension.h"
#include "extensions/common/switches.h"
#include "extensions/common/verifier_formats.h"
#include "koan/browser/containers/koan_container_extensions.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_container_proxies.h"
#include "koan/browser/containers/koan_container_proxy.h"
#include "koan/browser/containers/koan_history_profiles.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_profile_migration.h"
#include "koan/browser/profiles/koan_profile_migration_files.h"
#include "koan/browser/profiles/koan_profile_proxy.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_essentials_profiles.h"
#include "koan/browser/ui/views/koan_pinned_tabs.h"
#include "koan/browser/ui/views/koan_session_data.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "net/base/net_errors.h"
#include "net/base/network_anonymization_key.h"
#include "net/proxy_resolution/proxy_info.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "services/network/public/mojom/proxy_lookup_client.mojom.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace koan {

namespace {

// Upstream's test CRX, served as the Chrome Web Store's.
constexpr char kExtensionId[] = "lpbboafeefjeccjhdhcfdibnjcecpmhd";

// The folders the migration makes: a fresh "User Data" has only Default, so
// Chromium numbers the next ones from 1, in the containers' order.
constexpr char kWorkDir[] = "Profile 1";
constexpr char kPlayDir[] = "Profile 2";

constexpr char kLoginRealm[] = "https://login.example/";
constexpr char kBookmarkUrl[] = "https://bookmark.example/";

// A page that stores `who` in every kind of site storage, under the key
// `who` (two tabs of one profile share the origin), and registers a service
// worker (setUp()), and reads it all back (read()).
constexpr char kSitePage[] = R"(<!doctype html><title>site</title><script>
function openDb() {
  return new Promise((resolve, reject) => {
    const open = indexedDB.open('koan', 1);
    open.onupgradeneeded = () => open.result.createObjectStore('store');
    open.onsuccess = () => resolve(open.result);
    open.onerror = () => reject(open.error);
  });
}
async function setUp(who) {
  document.cookie = who + '=' + who + '; max-age=86400; path=/';
  localStorage.setItem(who, who);
  sessionStorage.setItem(who, who);
  const db = await openDb();
  await new Promise((resolve, reject) => {
    const tx = db.transaction('store', 'readwrite');
    tx.objectStore('store').put(who, who);
    tx.oncomplete = resolve;
    tx.onerror = () => reject(tx.error);
  });
  db.close();
  await navigator.serviceWorker.register('sw.js');
  await navigator.serviceWorker.ready;
  return 'done';
}
async function read(who) {
  const db = await openDb();
  const idb = await new Promise((resolve) => {
    const get = db.transaction('store').objectStore('store').get(who);
    get.onsuccess = () => resolve(get.result || '');
    get.onerror = () => resolve('');
  });
  db.close();
  const workers = await navigator.serviceWorker.getRegistrations();
  const cookie = document.cookie.split('; ').find(
      c => c.startsWith(who + '=')) || '';
  return [cookie.substring(who.length + 1), localStorage.getItem(who) || '',
          sessionStorage.getItem(who) || '', idb,
          String(workers.length)].join('|');
}
</script>)";
constexpr char kServiceWorker[] = "self.addEventListener('fetch', () => {});";

Profile* ProfileOf(content::WebContents* contents) {
  return contents ? Profile::FromBrowserContext(contents->GetBrowserContext())
                  : nullptr;
}

// What the site page stores for `who`, as read() reads it back: its cookie,
// Local Storage, session storage, IndexedDB, and one service worker.
std::string StoredFor(std::string_view who) {
  return base::StrCat({who, "|", who, "|", who, "|", who, "|1"});
}

// The same without the session storage, which a container tab never kept
// across a restart (the PR's notes).
std::string Persistent(std::string_view stored) {
  std::vector<std::string> parts = base::SplitString(
      stored, "|", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL);
  if (parts.size() == 5) {
    parts.erase(parts.begin() + 2);
  }
  return base::JoinString(parts, "|");
}

// Whether `profile`'s cookie jar has `who`'s cookie for `url`.
bool HasCookie(Profile* profile, const GURL& url, std::string_view who) {
  const std::string jar = content::GetCookies(profile, url);
  return std::ranges::contains(
      base::SplitString(jar, ";", base::TRIM_WHITESPACE,
                        base::SPLIT_WANT_NONEMPTY),
      base::StrCat({who, "=", who}));
}

class KoanProfileMigrationBrowserTest : public InProcessBrowserTest {
 public:
  // The containers are made in the test whose name starts with
  // `setup_prefix`, with the flag off; the flag is on in the others.
  explicit KoanProfileMigrationBrowserTest(
      std::string_view setup_prefix = "PRE_PRE_") {
    setup_ = base::StartsWith(
        testing::UnitTest::GetInstance()->current_test_info()->name(),
        setup_prefix);
    features_.InitWithFeatureState(features::kKoanRealProfiles, !setup_);
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    {
      base::ScopedAllowBlockingForTesting allow_blocking;
      ASSERT_TRUE(files_.CreateUniqueTempDir());
      base::FilePath source_root;
      ASSERT_TRUE(
          base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &source_root));
      ASSERT_TRUE(base::CopyFile(
          source_root.AppendASCII("chrome/test/data/extensions/api_test/"
                                  "webstore_inline_install/"
                                  "extension_with_host_permissions.crx"),
          Crx()));
      ASSERT_TRUE(base::WriteFile(files_.GetPath().AppendASCII("site.html"),
                                  kSitePage));
      ASSERT_TRUE(base::WriteFile(files_.GetPath().AppendASCII("sw.js"),
                                  kServiceWorker));
    }
    embedded_test_server()->ServeFilesFromDirectory(files_.GetPath());
    // One origin across the runs of a test (its pages' storage is the
    // origin's): the port the first run got, kept in "User Data", which
    // every run of a PRE_ chain shares.
    const base::FilePath port_file =
        command_line->GetSwitchValuePath(::switches::kUserDataDir)
            .AppendASCII("koan-test-port");
    int port = 0;
    {
      base::ScopedAllowBlockingForTesting allow_blocking;
      std::string text;
      if (!port_file.DirName().empty() &&
          base::ReadFileToString(port_file, &text)) {
        base::StringToInt(text, &port);
      }
    }
    ASSERT_TRUE(embedded_test_server()->InitializeAndListen(port));
    if (!port_file.DirName().empty() && port == 0) {
      base::ScopedAllowBlockingForTesting allow_blocking;
      ASSERT_TRUE(base::WriteFile(
          port_file, base::NumberToString(embedded_test_server()->port())));
    }
    // A test store, as the extension import's tests have it
    // (KoanExtensionsImportBrowserTest).
    command_line->AppendSwitchASCII(extensions::switches::kAppsGalleryURL,
                                    embedded_test_server()->GetURL("/").spec());
    command_line->AppendSwitchASCII(
        extensions::switches::kAppsGalleryDownloadURL,
        embedded_test_server()->GetURL("/%s.crx").spec());
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    embedded_test_server()->StartAcceptingConnections();
    SessionStartupPref::SetStartupPref(
        host(), SessionStartupPref(SessionStartupPref::LAST));
  }

 protected:
  Profile* host() { return browser()->GetProfile(); }
  TabStripModel* tabs() { return browser()->GetTabStripModel(); }

  base::FilePath Crx() {
    return files_.GetPath().AppendASCII(base::StrCat({kExtensionId, ".crx"}));
  }

  GURL SiteUrl(std::string_view who) {
    return embedded_test_server()->GetURL(base::StrCat({"/site.html?", who}));
  }

  // Opens the site page for `who` in a new tab of the shown Space and has it
  // store `who` everywhere.
  content::WebContents* OpenSite(std::string_view who) {
    if (!ui_test_utils::NavigateToURLWithDisposition(
            browser(), SiteUrl(who), WindowOpenDisposition::kNewForegroundTab,
            ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP)) {
      return nullptr;
    }
    content::WebContents* contents = tabs()->GetActiveWebContents();
    EXPECT_EQ("done",
              content::EvalJs(contents, base::StrCat({"setUp('", who, "')"})));
    return contents;
  }

  // The window's tab showing `who`'s page (loaded or not), or null.
  content::WebContents* SiteTab(std::string_view who) {
    for (int i = 0; i < tabs()->count(); ++i) {
      if (tabs()->GetWebContentsAt(i)->GetVisibleURL() == SiteUrl(who)) {
        return tabs()->GetWebContentsAt(i);
      }
    }
    return nullptr;
  }

  // What `who`'s tab, loaded, has stored (read()).
  std::string ReadSite(std::string_view who) {
    content::WebContents* contents = SiteTab(who);
    if (!contents) {
      return "(no tab)";
    }
    tabs()->ActivateTabAt(tabs()->GetIndexOfWebContents(contents));
    EXPECT_TRUE(content::WaitForLoadStop(contents));
    return content::EvalJs(contents, base::StrCat({"read('", who, "')"}))
        .ExtractString();
  }

  std::optional<KoanWorkspaceController::SpaceInfo> SpaceNamed(
      std::u16string_view name) {
    for (const auto& space : GetSpaces(browser())->GetSpaces()) {
      if (space.name == name) {
        return space;
      }
    }
    return std::nullopt;
  }

  // Adds a container named `name` (Settings' New Profile with the flag off);
  // returns its Serialize()d id.
  std::string AddContainer(const std::u16string& name) {
    ScopedListPrefUpdate update(host()->GetPrefs(), prefs::kUserContainers);
    std::optional<containers::UserContainer> container =
        containers::AddUserContainer(update.Get(), name);
    return container ? containers::Serialize(container->id) : std::string();
  }

  // A new Space with `container`, shown.
  void NewSpace(const std::u16string& name, const std::string& container) {
    KoanWorkspaceController* spaces = GetSpaces(browser());
    const size_t count = spaces->GetSpaces().size();
    spaces->CreateSpace(name, u"", {}, container);
    ASSERT_TRUE(WaitForSpaceCount(browser(), count + 1));
  }

  // The visits of `profile`'s history with `app_id` (nullopt: all).
  std::multiset<GURL> Visits(Profile* profile,
                             std::optional<std::string> app_id) {
    history::QueryOptions options;
    options.duplicate_policy = history::QueryOptions::KEEP_ALL_DUPLICATES;
    options.app_id = std::move(app_id);
    base::test::TestFuture<history::QueryResults> results;
    base::CancelableTaskTracker tracker;
    HistoryServiceFactory::GetForProfile(profile,
                                         ServiceAccessType::EXPLICIT_ACCESS)
        ->QueryHistory(u"", options, results.GetCallback(), &tracker);
    std::multiset<GURL> visits;
    for (const history::URLResult& result : results.Take()) {
      visits.insert(result.url());
    }
    return visits;
  }

  static void Wait(base::TimeDelta delay) {
    base::RunLoop loop;
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, loop.QuitClosure(), delay);
    loop.Run();
  }

  // Whether `profile`'s history has, within a while, no visit with `app_id`.
  bool NoVisitsWith(Profile* profile, const std::string& app_id) {
    for (int i = 0; i < 60; ++i) {
      if (Visits(profile, app_id).empty()) {
        return true;
      }
      Wait(base::Milliseconds(500));
    }
    return false;
  }

  void WaitForMigration() {
    base::test::TestFuture<void> done;
    real_profiles::WaitForContainerMigrationForTesting(done.GetCallback());
    ASSERT_TRUE(done.Wait());
  }

  base::FilePath UserDataDir() {
    return g_browser_process->profile_manager()->user_data_dir();
  }

  bool Exists(const base::FilePath& path) {
    base::ScopedAllowBlockingForTesting allow_blocking;
    return base::PathExists(path);
  }

  // The host's container partitions on disk (Storage/ext/koanuser*).
  std::vector<base::FilePath> HostContainerFolders() {
    base::ScopedAllowBlockingForTesting allow_blocking;
    std::vector<base::FilePath> folders;
    base::FileEnumerator ext(
        host()->GetPath().AppendASCII("Storage").AppendASCII("ext"),
        /*recursive=*/false, base::FileEnumerator::DIRECTORIES);
    for (base::FilePath folder = ext.Next(); !folder.empty();
         folder = ext.Next()) {
      if (folder.BaseName().MaybeAsASCII().starts_with("koanuser")) {
        folders.push_back(folder);
      }
    }
    return folders;
  }

  // The two containers, each in a Space with its site tab, with the flag
  // off; the Work container's second tab an Essential; a site tab in the
  // Default Space too.
  void SetUpContainers() {
    ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
    ASSERT_TRUE(OpenSite("default"));
    work_ = AddContainer(u"Work");
    play_ = AddContainer(u"Play");
    ASSERT_FALSE(work_.empty());
    ASSERT_FALSE(play_.empty());
    NewSpace(u"Work", work_);
    content::WebContents* work_tab = OpenSite("work");
    ASSERT_TRUE(work_tab);
    ASSERT_EQ(containers::SpaceContainerFromString(work_),
              containers::ContainerOf(work_tab));
    content::WebContents* essential = OpenSite("essential");
    ASSERT_TRUE(essential);
    GetPinnedTabs(browser())->AddToEssentials(
        tabs::TabInterface::GetFromContents(essential));
    NewSpace(u"Play", play_);
    content::WebContents* play_tab = OpenSite("play");
    ASSERT_TRUE(play_tab);
    ASSERT_EQ(containers::SpaceContainerFromString(play_),
              containers::ContainerOf(play_tab));
    // Tagged visits for each.
    ASSERT_FALSE(
        Visits(host(), containers::HistoryAppIdForProfile(work_)).empty());
    ASSERT_FALSE(
        Visits(host(), containers::HistoryAppIdForProfile(play_)).empty());
    base::RunLoop().RunUntilIdle();
    FlushSession(browser());
  }

  bool setup_ = false;
  std::string work_;
  std::string play_;
  base::ScopedTempDir files_;
  base::AutoReset<bool> publisher_check_off_ =
      extensions::DisablePublisherKeyVerificationForTests();

 private:
  base::test::ScopedFeatureList features_;
};

// --- Everything moves ---

class KoanProfileMigrationAllBrowserTest
    : public KoanProfileMigrationBrowserTest {
 protected:
  // The store extension in the host, on, pinned, with chrome.storage data;
  // the host's passwords, an address and a bookmark.
  void SetUpHostData() {
    Profile* profile = host();
    extensions::TestExtensionRegistryObserver installed(
        extensions::ExtensionRegistry::Get(profile), kExtensionId);
    scoped_refptr<extensions::CrxInstaller> installer =
        extensions::CrxInstaller::CreateSilent(profile);
    installer->set_expected_id(kExtensionId);
    installer->set_is_gallery_install(true);
    installer->set_allow_silent_install(true);
    installer->set_grant_permissions(true);
    installer->InstallCrx(Crx());
    scoped_refptr<const extensions::Extension> extension =
        installed.WaitForExtensionInstalled();
    ASSERT_TRUE(extension);
    ASSERT_TRUE(extension->from_webstore());
    extensions::ExtensionPrefs::Get(profile)->SetPinnedExtensions(
        {kExtensionId});
    base::test::TestFuture<extensions::StorageFrontend::ResultStatus> set;
    extensions::StorageFrontend::Get(profile)->Set(
        extension, extensions::StorageAreaNamespace::kLocal,
        base::DictValue().Set("fixture", "kept"), set.GetCallback());
    ASSERT_TRUE(set.Take().success);

    password_manager::StoredCredential login;
    login.scheme = password_manager::PasswordForm::Scheme::kHtml;
    login.signon_realm = kLoginRealm;
    login.url = GURL(kLoginRealm);
    login.username_value = u"ana";
    login.password_value =
        password_manager::PasswordString(std::u16string(u"s3cret"));
    base::RunLoop saved;
    ProfilePasswordStoreFactory::GetForProfile(
        profile, ServiceAccessType::IMPLICIT_ACCESS)
        ->AddLogin(std::move(login), saved.QuitClosure());
    saved.Run();

    autofill::PersonalDataManager* data =
        autofill::PersonalDataManagerFactory::GetForBrowserContext(profile);
    autofill::PersonalDataChangedWaiter changed(*data);
    data->address_data_manager().AddProfile(autofill::test::GetFullProfile());
    std::move(changed).Wait();

    bookmarks::BookmarkModel* bookmarks =
        BookmarkModelFactory::GetForBrowserContext(profile);
    bookmarks::test::WaitForBookmarkModelToLoad(bookmarks);
    bookmarks->AddURL(bookmarks->bookmark_bar_node(), 0, u"Koan",
                      GURL(kBookmarkUrl));
  }

  // The extension on in Work only, by Play's off-list (#473).
  void TurnExtensionOffInPlay() {
    ScopedListPrefUpdate update(host()->GetPrefs(), prefs::kUserContainers);
    ASSERT_TRUE(containers::SetExtensionsOff(
        update.Get(), *containers::SpaceContainerFromString(play_),
        {kExtensionId}));
  }

  std::string ExtensionStorageOf(Profile* profile) {
    const extensions::Extension* extension =
        extensions::ExtensionRegistry::Get(profile)
            ->enabled_extensions()
            .GetByID(kExtensionId);
    if (!extension) {
      return "(not installed)";
    }
    base::test::TestFuture<extensions::StorageFrontend::GetResult> result;
    extensions::StorageFrontend::Get(profile)->GetValues(
        extension, extensions::StorageAreaNamespace::kLocal, std::nullopt,
        result.GetCallback());
    std::optional<base::DictValue> data = result.Take().data;
    const std::string* fixture = data ? data->FindString("fixture") : nullptr;
    return fixture ? *fixture : "(none)";
  }

  // The host's shared data, copied into `profile`.
  void ExpectSharedData(Profile* profile) {
    password_manager::PasswordStoreResultsObserver results;
    ProfilePasswordStoreFactory::GetForProfile(
        profile, ServiceAccessType::EXPLICIT_ACCESS)
        ->GetAutofillableLogins(results.GetWeakPtr());
    const auto logins = results.WaitForResults();
    ASSERT_EQ(1u, logins.size());
    EXPECT_EQ(kLoginRealm, logins[0].signon_realm);
    EXPECT_EQ(u"ana", logins[0].username_value);

    autofill::PersonalDataManager* data =
        autofill::PersonalDataManagerFactory::GetForBrowserContext(profile);
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return !data->address_data_manager().GetProfiles().empty(); }));
    EXPECT_EQ(autofill::test::GetFullProfile().GetRawInfo(autofill::NAME_FULL),
              data->address_data_manager().GetProfiles()[0]->GetRawInfo(
                  autofill::NAME_FULL));

    bookmarks::BookmarkModel* bookmarks =
        BookmarkModelFactory::GetForBrowserContext(profile);
    bookmarks::test::WaitForBookmarkModelToLoad(bookmarks);
    EXPECT_TRUE(bookmarks->IsBookmarked(GURL(kBookmarkUrl)));
  }
};

IN_PROC_BROWSER_TEST_F(KoanProfileMigrationAllBrowserTest,
                       PRE_PRE_EachContainerBecomesItsProfile) {
  ASSERT_FALSE(real_profiles::IsEnabled());
  ASSERT_NO_FATAL_FAILURE(SetUpHostData());
  ASSERT_NO_FATAL_FAILURE(SetUpContainers());
  ASSERT_NO_FATAL_FAILURE(TurnExtensionOffInPlay());
  ASSERT_EQ(2u, HostContainerFolders().size());
}

IN_PROC_BROWSER_TEST_F(KoanProfileMigrationAllBrowserTest,
                       PRE_EachContainerBecomesItsProfile) {
  ASSERT_NO_FATAL_FAILURE(WaitForMigration());
  // Not done yet: the host's visits go once the profiles' copies are on
  // disk, at the next start.
  EXPECT_FALSE(real_profiles::IsContainerMigrationDone());
  EXPECT_TRUE(Exists(real_profiles::migration::JournalPath(UserDataDir())));

  // Two profiles, named and coloured as the containers were.
  const std::vector<real_profiles::KoanProfile> profiles =
      real_profiles::GetProfiles();
  ASSERT_EQ(2u, profiles.size());
  EXPECT_EQ(kWorkDir, profiles[0].dir);
  EXPECT_EQ("Work", profiles[0].name);
  EXPECT_EQ(tab_groups::TabGroupColorId::kBlue, profiles[0].color);
  EXPECT_EQ(kPlayDir, profiles[1].dir);
  EXPECT_EQ("Play", profiles[1].name);
  EXPECT_EQ(tab_groups::TabGroupColorId::kCyan, profiles[1].color);
  Profile* work = real_profiles::GetLoadedProfile(kWorkDir);
  Profile* play = real_profiles::GetLoadedProfile(kPlayDir);
  ASSERT_TRUE(work);
  ASSERT_TRUE(play);
  // Hidden from Chromium's own lists, with the container's name.
  ProfileAttributesEntry* entry =
      g_browser_process->profile_manager()
          ->GetProfileAttributesStorage()
          .GetProfileAttributesWithPath(work->GetPath());
  ASSERT_TRUE(entry);
  EXPECT_TRUE(entry->IsOmitted());
  EXPECT_EQ(u"Work", entry->GetLocalProfileName());

  // The host has no container left, and none of their data.
  EXPECT_TRUE(host()->GetPrefs()->GetList(prefs::kUserContainers).empty());
  EXPECT_TRUE(HostContainerFolders().empty());
  const real_profiles::migration::ContainerProfiles migrated =
      real_profiles::MigratedContainerProfiles();
  ASSERT_EQ(2u, migrated.size());
  std::string work_container;
  std::string play_container;
  for (const auto& [container, dir] : migrated) {
    (dir == kWorkDir ? work_container : play_container) = container;
    EXPECT_FALSE(host()->GetStoragePartition(
        containers::PartitionConfigFor(
            host(), *containers::SpaceContainerFromString(container)),
        /*can_create=*/false))
        << "the host never loaded " << container << "'s partition";
  }

  // Each tab is back in its profile, with every kind of its storage; the
  // host's Default tab keeps the host's.
  ASSERT_TRUE(base::test::RunUntil([&] {
    return SiteTab("work") && SiteTab("play") && SiteTab("essential") &&
           SiteTab("default");
  }));
  EXPECT_EQ(work, ProfileOf(SiteTab("work")));
  EXPECT_EQ(work, ProfileOf(SiteTab("essential")));
  EXPECT_EQ(play, ProfileOf(SiteTab("play")));
  EXPECT_EQ(host(), ProfileOf(SiteTab("default")));
  // (A container tab's session storage never came back after a restart:
  // the session records the namespace of the tab's default partition, not
  // its container's, so there is none to move. Default's tab keeps its.)
  EXPECT_EQ(Persistent(StoredFor("work")), Persistent(ReadSite("work")));
  EXPECT_EQ(Persistent(StoredFor("play")), Persistent(ReadSite("play")));
  EXPECT_EQ(StoredFor("default"), ReadSite("default"));
  EXPECT_EQ(Persistent(StoredFor("essential")),
            Persistent(ReadSite("essential")));
  // Its session data names its profile, no container.
  EXPECT_EQ(kWorkDir,
            GetTabSessionData(SiteTab("work"), kTabProfileSessionKey));
  EXPECT_EQ(
      "", GetTabSessionData(SiteTab("work"), containers::kContainerSessionKey));
  // The Essential is still one, in Work, and so in Work's grid (#780).
  EXPECT_TRUE(
      tabs::TabInterface::GetFromContents(SiteTab("essential"))->IsPinned());
  EXPECT_TRUE(base::test::RunUntil([&] {
    return GetEssentialsGrid(tabs::TabInterface::GetFromContents(
               SiteTab("essential"))) == kWorkDir;
  }));
  // The cookies are in each profile's own jar (os_crypt reads them), and
  // not the host's.
  EXPECT_TRUE(HasCookie(work, SiteUrl("work"), "work"));
  EXPECT_TRUE(HasCookie(work, SiteUrl("work"), "essential"));
  EXPECT_FALSE(HasCookie(work, SiteUrl("work"), "play"));
  EXPECT_TRUE(HasCookie(play, SiteUrl("play"), "play"));
  EXPECT_FALSE(HasCookie(play, SiteUrl("play"), "work"));
  EXPECT_TRUE(HasCookie(host(), SiteUrl("default"), "default"));
  EXPECT_FALSE(HasCookie(host(), SiteUrl("default"), "work"));
  EXPECT_FALSE(HasCookie(host(), SiteUrl("default"), "play"));

  // The Spaces use the profiles.
  std::optional<KoanWorkspaceController::SpaceInfo> work_space =
      SpaceNamed(u"Work");
  std::optional<KoanWorkspaceController::SpaceInfo> play_space =
      SpaceNamed(u"Play");
  ASSERT_TRUE(work_space);
  ASSERT_TRUE(play_space);
  EXPECT_EQ(kWorkDir, work_space->profile);
  EXPECT_EQ("", work_space->container);
  EXPECT_EQ(kPlayDir, play_space->profile);
  EXPECT_EQ("", play_space->container);

  // History: each container's visits are its profile's; the host keeps its
  // own, and its container visits until the next start.
  EXPECT_TRUE(Visits(work, std::nullopt).contains(SiteUrl("work")));
  EXPECT_TRUE(Visits(work, std::nullopt).contains(SiteUrl("essential")));
  EXPECT_FALSE(Visits(work, std::nullopt).contains(SiteUrl("play")));
  EXPECT_TRUE(Visits(play, std::nullopt).contains(SiteUrl("play")));
  EXPECT_FALSE(Visits(play, std::nullopt).contains(SiteUrl("work")));
  EXPECT_FALSE(Visits(work, std::nullopt).contains(SiteUrl("default")));
  EXPECT_TRUE(Visits(host(), std::string()).contains(SiteUrl("default")));
  EXPECT_TRUE(
      host()->GetPrefs()->GetList(prefs::kDeletedContainersHistory).empty());
  EXPECT_FALSE(
      Visits(host(), containers::HistoryAppIdForProfile(work_container))
          .empty());

  // The extension: installed where it was on, with its storage and pin;
  // not where it was off. The host keeps its own.
  EXPECT_EQ("kept", ExtensionStorageOf(work));
  EXPECT_TRUE(
      extensions::ExtensionPrefs::Get(work)->GetPinnedExtensions().size() == 1);
  EXPECT_FALSE(extensions::ExtensionRegistry::Get(play)->GetInstalledExtension(
      kExtensionId));
  EXPECT_EQ("kept", ExtensionStorageOf(host()));

  // Passwords, autofill and bookmarks: a copy in each.
  ASSERT_NO_FATAL_FAILURE(ExpectSharedData(work));
  ASSERT_NO_FATAL_FAILURE(ExpectSharedData(play));
  ASSERT_NO_FATAL_FAILURE(ExpectSharedData(host()));
  FlushSession(browser());
}

// A second start: the copies are there, so the host's container visits go
// (from a window, once the session is restored) and the migration is done;
// nothing more is made; each tab is still its profile's.
IN_PROC_BROWSER_TEST_F(KoanProfileMigrationAllBrowserTest,
                       EachContainerBecomesItsProfile) {
  ASSERT_NO_FATAL_FAILURE(WaitForMigration());
  EXPECT_TRUE(real_profiles::IsContainerMigrationDone());
  // The deletion runs from a window opened after it was queued (the first
  // one may have come before).
  CreateBrowser(host());
  ASSERT_EQ(2u, real_profiles::GetProfiles().size());
  EXPECT_FALSE(Exists(UserDataDir().AppendASCII("Profile 3")));
  EXPECT_FALSE(Exists(real_profiles::migration::JournalPath(UserDataDir())));
  Profile* work = real_profiles::GetLoadedProfile(kWorkDir);
  Profile* play = real_profiles::GetLoadedProfile(kPlayDir);
  ASSERT_TRUE(work);
  ASSERT_TRUE(play);
  for (const auto& [container, dir] :
       real_profiles::MigratedContainerProfiles()) {
    SCOPED_TRACE(container);
    EXPECT_TRUE(
        NoVisitsWith(host(), containers::HistoryAppIdForProfile(container)));
  }
  EXPECT_TRUE(Visits(host(), std::nullopt).contains(SiteUrl("default")));
  EXPECT_TRUE(Visits(work, std::nullopt).contains(SiteUrl("work")));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return SiteTab("work") && SiteTab("play"); }));
  EXPECT_EQ(work, ProfileOf(SiteTab("work")));
  EXPECT_EQ(play, ProfileOf(SiteTab("play")));
  EXPECT_EQ(Persistent(StoredFor("work")), Persistent(ReadSite("work")));
  EXPECT_EQ("kept", ExtensionStorageOf(work));
  // Installed once: the second start found it there.
  EXPECT_TRUE(
      extensions::ExtensionRegistry::Get(work)->enabled_extensions().Contains(
          kExtensionId));
  EXPECT_FALSE(extensions::ExtensionRegistry::Get(play)->GetInstalledExtension(
      kExtensionId));
}

// --- An extension that opens a page on install (#799) ---

// The URLs of the tabs added to a tab strip, as they are added.
class AddedTabs : public TabStripModelObserver {
 public:
  explicit AddedTabs(TabStripModel* model) { model->AddObserver(this); }

  bool Saw(const GURL& url) const { return urls_.contains(url); }

 private:
  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override {
    if (change.type() != TabStripModelChange::kInserted) {
      return;
    }
    for (const TabStripModelChange::ContentsWithIndex& inserted :
         change.GetInsert()->contents) {
      urls_.insert(inserted.contents->GetVisibleURL());
    }
  }

  std::set<GURL> urls_;
};

// The store extension is one that opens its page on install (as Dark Reader
// opens its help): the user installed nothing when the migration installs
// it into each profile, so the page it opens there closes at once.
class KoanProfileMigrationWelcomeBrowserTest
    : public KoanProfileMigrationAllBrowserTest {
 public:
  // Before the base's, which starts serving the store (a migration's
  // download waits for it): the CRX needs the extension system's client,
  // which only exists once the browser has started.
  void SetUpOnMainThread() override {
    WriteWelcomeCrx();
    KoanProfileMigrationAllBrowserTest::SetUpOnMainThread();
  }

 protected:
  // Signed with the test store's key: the same id as kExtensionId.
  void WriteWelcomeCrx() {
    base::ScopedAllowBlockingForTesting allow_blocking;
    base::ScopedTempDir source;
    ASSERT_TRUE(source.CreateUniqueTempDir());
    ASSERT_TRUE(base::WriteFile(source.GetPath().AppendASCII("manifest.json"),
                                R"({"name": "Welcome Test", "version": "1.0",
                            "manifest_version": 3,
                            "background": {"service_worker": "sw.js"}})"));
    ASSERT_TRUE(base::WriteFile(source.GetPath().AppendASCII("welcome.html"),
                                "Welcome!"));
    ASSERT_TRUE(
        base::WriteFile(source.GetPath().AppendASCII("sw.js"),
                        R"(chrome.runtime.onInstalled.addListener(details => {
             if (details.reason === 'install') {
               chrome.tabs.create({url: 'welcome.html'});
             }
           });)"));
    base::FilePath source_root;
    ASSERT_TRUE(
        base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &source_root));
    extensions::ExtensionCreator creator;
    ASSERT_TRUE(creator.Run(
        source.GetPath(), Crx(),
        source_root.AppendASCII("chrome/test/data/extensions/api_test/"
                                "webstore_inline_install/"
                                "extension_with_host_permissions.pem"),
        base::FilePath(), extensions::ExtensionCreator::kOverwriteCRX))
        << creator.error_message();
  }

  static GURL WelcomeUrl() {
    return GURL(
        base::StrCat({"chrome-extension://", kExtensionId, "/welcome.html"}));
  }

  bool HasWelcomeTab() {
    for (int i = 0; i < tabs()->count(); ++i) {
      if (tabs()->GetWebContentsAt(i)->GetVisibleURL() == WelcomeUrl()) {
        return true;
      }
    }
    return false;
  }
};

// The user installs it in the host (its page opens, and they close it), and
// has the two containers, with the flag off.
IN_PROC_BROWSER_TEST_F(KoanProfileMigrationWelcomeBrowserTest,
                       PRE_PRE_ClosesTheTabsOpenedOnInstall) {
  AddedTabs added(tabs());
  ASSERT_NO_FATAL_FAILURE(SetUpHostData());
  ASSERT_TRUE(base::test::RunUntil([&] { return added.Saw(WelcomeUrl()); }));
  for (int i = tabs()->count() - 1; i >= 0; --i) {
    if (tabs()->GetWebContentsAt(i)->GetVisibleURL() == WelcomeUrl()) {
      tabs()->CloseWebContentsAt(i, TabCloseTypes::CLOSE_NONE);
    }
  }
  ASSERT_FALSE(HasWelcomeTab());
  ASSERT_NO_FATAL_FAILURE(SetUpContainers());
}

// The migration installs it into each profile: its page opens in each
// profile's Space and closes at once.
IN_PROC_BROWSER_TEST_F(KoanProfileMigrationWelcomeBrowserTest,
                       PRE_ClosesTheTabsOpenedOnInstall) {
  AddedTabs added(tabs());
  ASSERT_NO_FATAL_FAILURE(WaitForMigration());
  Profile* work = real_profiles::GetLoadedProfile(kWorkDir);
  ASSERT_TRUE(work);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return extensions::ExtensionRegistry::Get(work)
        ->enabled_extensions()
        .Contains(kExtensionId);
  }));
  ASSERT_TRUE(base::test::RunUntil([&] { return added.Saw(WelcomeUrl()); }));
  EXPECT_TRUE(base::test::RunUntil([&] { return !HasWelcomeTab(); }));
  // A while later, none came back.
  Wait(base::Seconds(2));
  EXPECT_FALSE(HasWelcomeTab());
}

// The next start has none either (none was in the session).
IN_PROC_BROWSER_TEST_F(KoanProfileMigrationWelcomeBrowserTest,
                       ClosesTheTabsOpenedOnInstall) {
  ASSERT_NO_FATAL_FAILURE(WaitForMigration());
  EXPECT_FALSE(HasWelcomeTab());
}

// --- A start killed between the moves resumes ---

class KoanProfileMigrationCrashBrowserTest
    : public KoanProfileMigrationBrowserTest {
 protected:
  void SetUpInProcessBrowserTestFixture() override {
    KoanProfileMigrationBrowserTest::SetUpInProcessBrowserTestFixture();
    // The run after the containers are made stops after the first move.
    const std::string name =
        testing::UnitTest::GetInstance()->current_test_info()->name();
    if (name.starts_with("PRE_") && !name.starts_with("PRE_PRE_")) {
      real_profiles::SetContainerMigrationStopForTesting(1);
    }
  }
  void TearDownInProcessBrowserTestFixture() override {
    real_profiles::SetContainerMigrationStopForTesting(std::nullopt);
    KoanProfileMigrationBrowserTest::TearDownInProcessBrowserTestFixture();
  }
};

IN_PROC_BROWSER_TEST_F(KoanProfileMigrationCrashBrowserTest,
                       PRE_PRE_ResumesAfterACrash) {
  ASSERT_NO_FATAL_FAILURE(SetUpContainers());
}

IN_PROC_BROWSER_TEST_F(KoanProfileMigrationCrashBrowserTest,
                       PRE_ResumesAfterACrash) {
  // Killed after Work's folder moved: nothing registered, the journal kept,
  // Play's folder where it was. (This run goes on, as a killed one wouldn't:
  // its restore makes Work's partition again, empty, which the next start
  // leaves unreachable.)
  EXPECT_FALSE(real_profiles::IsContainerMigrationDone());
  EXPECT_TRUE(Exists(real_profiles::migration::JournalPath(UserDataDir())));
  EXPECT_TRUE(Exists(UserDataDir().AppendASCII(kWorkDir)));
  EXPECT_FALSE(Exists(UserDataDir().AppendASCII(kPlayDir)));
  EXPECT_TRUE(real_profiles::GetProfiles().empty());
  EXPECT_EQ(2u, host()->GetPrefs()->GetList(prefs::kUserContainers).size());
  ASSERT_TRUE(base::test::RunUntil([&] { return SiteTab("play") != nullptr; }));
  EXPECT_EQ(Persistent(StoredFor("play")), Persistent(ReadSite("play")));
  FlushSession(browser());
}

IN_PROC_BROWSER_TEST_F(KoanProfileMigrationCrashBrowserTest,
                       ResumesAfterACrash) {
  ASSERT_NO_FATAL_FAILURE(WaitForMigration());
  ASSERT_EQ(2u, real_profiles::GetProfiles().size());
  Profile* work = real_profiles::GetLoadedProfile(kWorkDir);
  Profile* play = real_profiles::GetLoadedProfile(kPlayDir);
  ASSERT_TRUE(work);
  ASSERT_TRUE(play);
  EXPECT_TRUE(HasCookie(work, SiteUrl("work"), "work"));
  EXPECT_TRUE(HasCookie(play, SiteUrl("play"), "play"));
  EXPECT_FALSE(HasCookie(host(), SiteUrl("work"), "work"));
  EXPECT_TRUE(host()->GetPrefs()->GetList(prefs::kUserContainers).empty());
  ASSERT_TRUE(
      base::test::RunUntil([&] { return SiteTab("work") && SiteTab("play"); }));
  EXPECT_EQ(work, ProfileOf(SiteTab("work")));
  EXPECT_EQ(play, ProfileOf(SiteTab("play")));
  EXPECT_EQ(Persistent(StoredFor("work")), Persistent(ReadSite("work")));
  EXPECT_EQ(Persistent(StoredFor("play")), Persistent(ReadSite("play")));
  // Neither container's partition is the host's any more.
  for (const auto& [container, dir] :
       real_profiles::MigratedContainerProfiles()) {
    EXPECT_FALSE(host()->GetStoragePartition(
        containers::PartitionConfigFor(
            host(), *containers::SpaceContainerFromString(container)),
        /*can_create=*/false))
        << container;
  }
}

// --- A failed move rolls everything back ---

class KoanProfileMigrationRollbackBrowserTest
    : public KoanProfileMigrationBrowserTest {
 public:
  KoanProfileMigrationRollbackBrowserTest()
      : KoanProfileMigrationBrowserTest("PRE_") {}

 protected:
  void SetUpInProcessBrowserTestFixture() override {
    KoanProfileMigrationBrowserTest::SetUpInProcessBrowserTestFixture();
    if (!setup_) {
      // Play's move fails, after Work's was done.
      real_profiles::SetContainerMigrationFailureForTesting(1);
    }
  }
  void TearDownInProcessBrowserTestFixture() override {
    real_profiles::SetContainerMigrationFailureForTesting(std::nullopt);
    KoanProfileMigrationBrowserTest::TearDownInProcessBrowserTestFixture();
  }
};

IN_PROC_BROWSER_TEST_F(KoanProfileMigrationRollbackBrowserTest,
                       PRE_RollsBackAndContainersKeepWorking) {
  ASSERT_NO_FATAL_FAILURE(SetUpContainers());
}

IN_PROC_BROWSER_TEST_F(KoanProfileMigrationRollbackBrowserTest,
                       RollsBackAndContainersKeepWorking) {
  ASSERT_NO_FATAL_FAILURE(WaitForMigration());
  EXPECT_FALSE(real_profiles::IsContainerMigrationDone());
  EXPECT_EQ(1, g_browser_process->local_state()
                   ->GetDict(prefs::kProfileMigration)
                   .FindInt(real_profiles::migration::kFailedAttemptsKey));
  EXPECT_FALSE(Exists(real_profiles::migration::JournalPath(UserDataDir())));
  EXPECT_TRUE(real_profiles::GetProfiles().empty());
  EXPECT_TRUE(real_profiles::MigratedContainerProfiles().empty());
  EXPECT_FALSE(Exists(UserDataDir().AppendASCII(kWorkDir)));
  EXPECT_FALSE(Exists(UserDataDir().AppendASCII(kPlayDir)));
  // The containers are as they were, with their data.
  EXPECT_EQ(2u, host()->GetPrefs()->GetList(prefs::kUserContainers).size());
  EXPECT_EQ(2u, HostContainerFolders().size());
  ASSERT_TRUE(
      base::test::RunUntil([&] { return SiteTab("work") && SiteTab("play"); }));
  EXPECT_EQ(host(), ProfileOf(SiteTab("work")));
  EXPECT_TRUE(containers::ContainerOf(SiteTab("work")));
  EXPECT_EQ(Persistent(StoredFor("work")), Persistent(ReadSite("work")));
  EXPECT_EQ(Persistent(StoredFor("play")), Persistent(ReadSite("play")));
}

// --- A container with a proxy keeps it (#795) ---

// What a request for `url` goes through in `partition`, as a PAC string.
std::string LookUpProxy(content::StoragePartition* partition, const GURL& url) {
  class Lookup : public network::mojom::ProxyLookupClient {
   public:
    void OnProxyLookupComplete(
        int32_t net_error,
        const std::optional<net::ProxyInfo>& proxy_info) override {
      result.SetValue(net_error != net::OK || !proxy_info
                          ? "error"
                          : proxy_info->proxy_list().ToPacString());
    }
    mojo::Receiver<network::mojom::ProxyLookupClient> receiver{this};
    base::test::TestFuture<std::string> result;
  } lookup;
  partition->GetNetworkContext()->LookUpProxyForURL(
      url, net::NetworkAnonymizationKey(),
      lookup.receiver.BindNewPipeAndPassRemote());
  return lookup.result.Get();
}

constexpr char kTunnelProxy[] = "socks5://127.0.0.1:1080";

// A "User Data" whose migration was done at version 1 (#757), which kept the
// container with a proxy of its own: version 2 migrates it with its proxy.
class KoanProfileMigrationProxyBrowserTest
    : public KoanProfileMigrationBrowserTest {
 protected:
  base::DictValue MigrationPref() {
    return g_browser_process->local_state()
        ->GetDict(prefs::kProfileMigration)
        .Clone();
  }

  // The profile the Tunnel container became, checked; and with `done`, the
  // migration marked done at version 2 (a run that copied history is done
  // at the next start, as #757's).
  void ExpectTunnelProfile(bool done) {
    ASSERT_EQ(1u, real_profiles::GetProfiles().size());
    const real_profiles::KoanProfile listed = real_profiles::GetProfiles()[0];
    EXPECT_EQ("Tunnel", listed.name);
    EXPECT_EQ(containers::ProxySetting{.server = kTunnelProxy},
              real_profiles::ProfileProxy::ProxySettingOf(listed.dir));
    Profile* tunnel = real_profiles::GetLoadedProfile(listed.dir);
    ASSERT_TRUE(tunnel);
    // Its network context goes through it, loopback included.
    EXPECT_EQ("SOCKS5 127.0.0.1:1080",
              LookUpProxy(tunnel->GetDefaultStoragePartition(),
                          GURL("http://localhost:3000/")));
    EXPECT_EQ(real_profiles::migration::ContainerProfiles(
                  {{tunnel_container_, listed.dir}}),
              real_profiles::MigratedContainerProfiles());
    // Its Space uses the profile; the host keeps no container.
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return SpaceNamed(u"Tunnel").has_value(); }));
    const std::optional<KoanWorkspaceController::SpaceInfo> space =
        SpaceNamed(u"Tunnel");
    ASSERT_TRUE(space);
    EXPECT_EQ(listed.dir, space->profile);
    EXPECT_TRUE(host()->GetPrefs()->GetList(prefs::kUserContainers).empty());
    if (done) {
      EXPECT_EQ(real_profiles::migration::kVersion,
                MigrationPref().FindInt(real_profiles::migration::kVersionKey));
      EXPECT_FALSE(
          Exists(real_profiles::migration::JournalPath(UserDataDir())));
    }
  }

  std::string tunnel_container_;
};

IN_PROC_BROWSER_TEST_F(KoanProfileMigrationProxyBrowserTest,
                       PRE_PRE_MovesAContainerWithItsProxy) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  const std::string tunnel = AddContainer(u"Tunnel");
  ASSERT_FALSE(tunnel.empty());
  ASSERT_TRUE(containers::ContainerProxies::For(host())->SetProxySetting(
      *containers::SpaceContainerFromString(tunnel),
      containers::ProxySetting{.server = kTunnelProxy}));
  // Its Space holds only its empty tab: it must still be there at the third
  // start (#819).
  NewSpace(u"Tunnel", tunnel);
  // As #757 left it: done, the container with a proxy kept.
  g_browser_process->local_state()->SetDict(
      prefs::kProfileMigration,
      base::DictValue().Set(real_profiles::migration::kVersionKey, 1));
  ASSERT_NO_FATAL_FAILURE(QuitLikeAUser(browser()));
}

IN_PROC_BROWSER_TEST_F(KoanProfileMigrationProxyBrowserTest,
                       PRE_MovesAContainerWithItsProxy) {
  ASSERT_NO_FATAL_FAILURE(WaitForMigration());
  ASSERT_EQ(1u, real_profiles::MigratedContainerProfiles().size());
  tunnel_container_ = real_profiles::MigratedContainerProfiles().begin()->first;
  ASSERT_NO_FATAL_FAILURE(ExpectTunnelProfile(/*done=*/false));
  ASSERT_NO_FATAL_FAILURE(QuitLikeAUser(browser()));
}

// A start after it changes nothing.
IN_PROC_BROWSER_TEST_F(KoanProfileMigrationProxyBrowserTest,
                       MovesAContainerWithItsProxy) {
  ASSERT_NO_FATAL_FAILURE(WaitForMigration());
  ASSERT_EQ(1u, real_profiles::MigratedContainerProfiles().size());
  tunnel_container_ = real_profiles::MigratedContainerProfiles().begin()->first;
  ASSERT_NO_FATAL_FAILURE(ExpectTunnelProfile(/*done=*/true));
}

// --- A migrated Space with only its empty tab (#819) ---

// A container's Space that holds only its hidden empty tab, with the flag
// off; then three starts with the flag on: the first migrates it, and the
// Space is there after each, with the profile, its one tab the empty tab,
// which is the host's (real-profiles.md, "The Space's empty tab stays the
// host's").
class KoanProfileMigrationEmptySpaceBrowserTest
    : public KoanProfileMigrationBrowserTest {
 public:
  KoanProfileMigrationEmptySpaceBrowserTest()
      : KoanProfileMigrationBrowserTest("PRE_PRE_PRE_") {}

 protected:
  // The Space, with the profile Plain became and only its empty tab, the
  // host's.
  void ExpectEmptySpace() {
    ASSERT_NO_FATAL_FAILURE(WaitForMigration());
    ASSERT_EQ(1u, real_profiles::GetProfiles().size());
    const std::string dir = real_profiles::GetProfiles()[0].dir;
    const auto only_empty_tab = [&] {
      const std::optional<KoanWorkspaceController::SpaceInfo> space =
          SpaceNamed(u"Plain");
      if (!space) {
        return false;
      }
      const std::vector<int> indices = TabsOfSpace(tabs(), space->id);
      if (indices.size() != 1u) {
        return false;
      }
      content::WebContents* contents = tabs()->GetWebContentsAt(indices[0]);
      return IsEmptyTab(tabs()->GetTabAtIndex(indices[0])) &&
             ProfileOf(contents) == host() &&
             !containers::ContainerOf(contents);
    };
    ASSERT_TRUE(base::test::RunUntil(only_empty_tab))
        << base::JoinString(SpaceNames(browser()), u", ");
    EXPECT_EQ(dir, SpaceNamed(u"Plain")->profile);
  }
};

IN_PROC_BROWSER_TEST_F(KoanProfileMigrationEmptySpaceBrowserTest,
                       PRE_PRE_PRE_EmptySpaceSurvivesThreeStarts) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  const std::string plain = AddContainer(u"Plain");
  ASSERT_FALSE(plain.empty());
  NewSpace(u"Plain", plain);
  ASSERT_NO_FATAL_FAILURE(QuitLikeAUser(browser()));
}

IN_PROC_BROWSER_TEST_F(KoanProfileMigrationEmptySpaceBrowserTest,
                       PRE_PRE_EmptySpaceSurvivesThreeStarts) {
  ASSERT_NO_FATAL_FAILURE(ExpectEmptySpace());
  ASSERT_NO_FATAL_FAILURE(QuitLikeAUser(browser()));
}

IN_PROC_BROWSER_TEST_F(KoanProfileMigrationEmptySpaceBrowserTest,
                       PRE_EmptySpaceSurvivesThreeStarts) {
  ASSERT_NO_FATAL_FAILURE(ExpectEmptySpace());
  ASSERT_NO_FATAL_FAILURE(QuitLikeAUser(browser()));
}

IN_PROC_BROWSER_TEST_F(KoanProfileMigrationEmptySpaceBrowserTest,
                       EmptySpaceSurvivesThreeStarts) {
  ASSERT_NO_FATAL_FAILURE(ExpectEmptySpace());
}

}  // namespace

}  // namespace koan
