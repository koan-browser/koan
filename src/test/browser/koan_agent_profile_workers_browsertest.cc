// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// What a saved profile's extensions see of an agent's tabs in that profile
// with Your extensions off (#798, tracker #742,
// .agent/notes/upstream/real-profiles.md "Agent tabs in a real profile").
// With features::kKoanRealProfiles on, an agent's Work tab runs in renderer
// processes of its own without Work's extensions (#760). Its pages use no
// service worker and no shared worker either (those run in the user's
// processes, where Work's webRequest listeners would see their fetches), and
// Work's extensions with the tabs permission don't list the tab, its Space or
// get their events, nor count it in a tab's index or let an index name it
// (#796). Your extensions on, and the flag off, nothing changes.

#include <memory>
#include <optional>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/values.h"
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "chrome/browser/extensions/extension_tab_util.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_group.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "extensions/browser/background_script_executor.h"
#include "extensions/common/extension.h"
#include "extensions/test/extension_test_message_listener.h"
#include "extensions/test/test_extension_dir.h"
#include "koan/browser/containers/koan_agent_access.h"
#include "koan/browser/containers/koan_agent_containers.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_profile_windows.h"
#include "koan/browser/ui/views/koan_space_profiles.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace koan {

namespace {

using containers::AgentCapability;

// The profile's extension: keeps the URLs its webRequest listener sees
// (self.seen) and the tabs and tab groups events it gets (self.tabEvents,
// "<event>:id=<id>;<url or title>").
constexpr char kManifest[] = R"({
  "name": "Koan agent workers test",
  "version": "1",
  "manifest_version": 3,
  "permissions": ["webRequest", "tabs", "tabGroups"],
  "host_permissions": ["<all_urls>"],
  "background": {"service_worker": "background.js"}
})";
constexpr char kBackground[] = R"(
  self.seen = [];
  self.tabEvents = [];
  const note = (name, id, text) =>
      self.tabEvents.push(name + ':id=' + id + ';' + (text || ''));
  chrome.webRequest.onBeforeRequest.addListener(
      (details) => { self.seen.push(details.url); }, {urls: ['<all_urls>']});
  chrome.tabs.onCreated.addListener(
      (tab) => note('created', tab.id, tab.pendingUrl || tab.url));
  chrome.tabs.onUpdated.addListener(
      (id, change, tab) => note('updated', id, tab.url));
  chrome.tabs.onActivated.addListener(
      (info) => note('activated', info.tabId));
  chrome.tabs.onRemoved.addListener((id) => note('removed', id));
  chrome.tabGroups.onCreated.addListener(
      (group) => note('group', group.id, group.title));
  chrome.tabGroups.onUpdated.addListener(
      (group) => note('group', group.id, group.title));
  chrome.test.sendMessage('ready');
)";

// The site's files, under /koan/. The service worker serves every request of
// its scope by fetching it, and claims the page that registers it; the
// shared and dedicated workers fetch /koan/data?<their query>-fetch.
constexpr char kPage[] = "<!doctype html><title>koan</title><body>koan";
constexpr char kServiceWorker[] = R"(
  self.addEventListener('install', () => self.skipWaiting());
  self.addEventListener('activate',
      (event) => event.waitUntil(self.clients.claim()));
  self.addEventListener('fetch',
      (event) => event.respondWith(fetch(event.request)));
)";
constexpr char kSharedWorker[] = R"(
  self.onconnect = (event) => {
    const port = event.ports[0];
    fetch('/koan/data?' + location.search.slice(1) + '-fetch').then(
        () => port.postMessage('fetched'), () => port.postMessage('error'));
  };
)";
constexpr char kDedicatedWorker[] = R"(
  fetch('/koan/data?' + location.search.slice(1) + '-fetch').then(
      () => postMessage('fetched'), () => postMessage('error'));
)";

std::unique_ptr<net::test_server::HttpResponse> ServeSite(
    const net::test_server::HttpRequest& request) {
  const GURL url = request.GetURL();
  if (!url.path().starts_with("/koan/")) {
    return nullptr;
  }
  auto response = std::make_unique<net::test_server::BasicHttpResponse>();
  response->AddCustomHeader("Cache-Control", "no-store");
  if (url.path() == "/koan/sw.js") {
    response->set_content_type("text/javascript");
    response->set_content(kServiceWorker);
  } else if (url.path() == "/koan/shared.js") {
    response->set_content_type("text/javascript");
    response->set_content(kSharedWorker);
  } else if (url.path() == "/koan/worker.js") {
    response->set_content_type("text/javascript");
    response->set_content(kDedicatedWorker);
  } else if (url.path() == "/koan/data") {
    response->set_content_type("text/plain");
    response->set_content("ok");
  } else {
    response->set_content_type("text/html");
    response->set_content(kPage);
  }
  return response;
}

constexpr char kRegister[] =
    "navigator.serviceWorker.register('/koan/sw.js', {scope: '/koan/'})"
    ".then(() => navigator.serviceWorker.ready).then(() => 'ok',"
    " () => 'error')";
constexpr char kGetRegistration[] =
    "navigator.serviceWorker.getRegistration('/koan/').then("
    "(registration) => registration ? 'found' : 'none', () => 'error')";
constexpr char kControlled[] = "!!navigator.serviceWorker.controller";

std::string FetchScript(const std::string& marker) {
  return base::StrCat(
      {"fetch('/koan/data?", marker, "').then(() => 'loaded', () => 'error')"});
}

// What a new SharedWorker or Worker of `script` with `marker` as its query
// says: "fetched" (it fetched), or "error" (it couldn't start).
std::string SharedWorkerScript(const std::string& marker) {
  return base::StrCat(
      {"new Promise((resolve) => {"
       "  const worker = new SharedWorker('/koan/shared.js?",
       marker,
       "');"
       "  worker.onerror = () => resolve('error');"
       "  worker.port.onmessage = (event) => resolve(event.data);"
       "  worker.port.start();"
       "})"});
}
std::string DedicatedWorkerScript(const std::string& marker) {
  return base::StrCat(
      {"new Promise((resolve) => {"
       "  const worker = new Worker('/koan/worker.js?",
       marker,
       "');"
       "  worker.onerror = () => resolve('error');"
       "  worker.onmessage = (event) => resolve(event.data);"
       "})"});
}

std::string IdText(content::WebContents* contents) {
  return base::StrCat(
      {"id=",
       base::NumberToString(extensions::ExtensionTabUtil::GetTabId(contents)),
       ";"});
}

class KoanAgentProfileWorkersBrowserTest : public InProcessBrowserTest {
 public:
  KoanAgentProfileWorkersBrowserTest() {
    features_.InitAndEnableFeature(features::kKoanRealProfiles);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    https_.SetSSLConfig(net::EmbeddedTestServer::CERT_TEST_NAMES);
    https_.RegisterRequestHandler(base::BindRepeating(&ServeSite));
    ASSERT_TRUE(https_.Start());
    ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
    const std::optional<std::string> dir = CreateSpaceProfile(host(), u"Work");
    ASSERT_TRUE(dir);
    dir_ = *dir;
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return real_profiles::GetLoadedProfile(dir_) != nullptr; }));
    work_ = real_profiles::GetLoadedProfile(dir_);
  }

  void TearDownOnMainThread() override {
    work_ = nullptr;
    InProcessBrowserTest::TearDownOnMainThread();
  }

 protected:
  Profile* host() { return browser()->GetProfile(); }
  Profile* work() { return work_; }
  GURL Url(const std::string& query) {
    return https_.GetURL("a.test", "/koan/page.html?" + query);
  }

  // "What agents can use", as Settings sets it: in the host's prefs.
  void SetHostSwitch(AgentCapability capability, bool on) {
    host()->GetPrefs()->SetBoolean(containers::AgentAccessPref(capability), on);
  }

  // A tab of the user's own in Work (its Space), loaded.
  content::WebContents* UserWorkTab(const GURL& url) {
    content::WebContents* tab = OpenTabInProfileSpace(
        work(), url, ui::PAGE_TRANSITION_TYPED, /*foreground=*/true);
    EXPECT_TRUE(tab);
    if (tab) {
      EXPECT_TRUE(content::WaitForLoadStop(tab));
      EXPECT_FALSE(containers::IsAgentTab(tab));
    }
    return tab;
  }

  // A task in Work (AgentMode::kProfile), started.
  std::optional<containers::AgentContainer> StartWorkTask() {
    base::test::TestFuture<containers::AgentContainerResult> started;
    containers::StartAgentContainer(
        work(),
        {.mode = containers::AgentMode::kProfile, .space_name = u"Work job"},
        started.GetCallback());
    const containers::AgentContainerResult& result = started.Get();
    return result.has_value() ? std::make_optional(*result) : std::nullopt;
  }

  // An agent's tab of `task`, loaded.
  content::WebContents* AgentTab(const containers::AgentContainer& task,
                                 const GURL& url) {
    content::WebContents* tab = containers::OpenAgentTab(work(), task.id, url);
    EXPECT_TRUE(tab);
    if (tab) {
      EXPECT_TRUE(content::WaitForLoadStop(tab));
      EXPECT_TRUE(containers::HasAgentProcesses(tab));
    }
    return tab;
  }

  void LoadWorkExtension() {
    dir_ext_.WriteManifest(kManifest);
    dir_ext_.WriteFile(FILE_PATH_LITERAL("background.js"), kBackground);
    ExtensionTestMessageListener ready("ready");
    scoped_refptr<const extensions::Extension> extension =
        extensions::ChromeTestExtensionLoader(work()).LoadExtension(
            dir_ext_.UnpackedPath());
    ASSERT_TRUE(extension);
    extension_id_ = extension->id();
    ASSERT_TRUE(ready.WaitUntilSatisfied());
  }

  // What `expression` (a promise of a string) gives in the extension's
  // background.
  std::string RunInBackground(const std::string& expression) {
    base::Value result = extensions::BackgroundScriptExecutor::ExecuteScript(
        work(), extension_id_,
        base::StrCat({"Promise.resolve(", expression,
                      ").then((result) => chrome.test.sendScriptResult("
                      "String(result)));"}),
        extensions::BackgroundScriptExecutor::ResultCapture::kSendScriptResult);
    return result.is_string() ? result.GetString() : std::string();
  }

  // Whether `list` (self.seen, self.tabEvents) has an entry with `text`.
  bool Has(const std::string& list, const std::string& text) {
    return RunInBackground(base::StrCat({"self.", list, ".some((entry) => ",
                                         "entry.includes('", text, "'))"})) ==
           "true";
  }

  // Waits until the extension's webRequest listener has seen `marker`: what
  // it got before then, it has handled.
  bool WaitUntilSeen(const std::string& marker) {
    return base::test::RunUntil([&] { return Has("seen", marker); });
  }

  // The tabs that tabs.query({}), windows.getAll({populate: true}) and the
  // tab groups that tabGroups.query({}) give the extension, one
  // "id=<id>;<url or title>" per line.
  std::string QueriedTabs() {
    return RunInBackground(
        "chrome.tabs.query({}).then((tabs) => tabs.map("
        "(tab) => 'id=' + tab.id + ';' + tab.url).join('\\n'))");
  }
  std::string PopulatedWindows() {
    return RunInBackground(
        "chrome.windows.getAll({populate: true}).then((windows) => "
        "windows.flatMap((window) => window.tabs).map("
        "(tab) => 'id=' + tab.id + ';' + tab.url).join('\\n'))");
  }
  std::string QueriedGroups() {
    return RunInBackground(
        "chrome.tabGroups.query({}).then((groups) => groups.map("
        "(group) => 'id=' + group.id + ';' + group.title).join('\\n'))");
  }
  std::string GetTab(content::WebContents* contents) {
    return RunInBackground(base::StrCat(
        {"chrome.tabs.get(",
         base::NumberToString(extensions::ExtensionTabUtil::GetTabId(contents)),
         ").then(() => 'found', () => 'error')"}));
  }

  // The user's own Work tab registers the site's service worker, which then
  // controls it; Work's extension sees what the worker fetches.
  content::WebContents* UserTabWithServiceWorker() {
    content::WebContents* user = UserWorkTab(Url("user-page"));
    if (!user) {
      return nullptr;
    }
    EXPECT_EQ("ok", content::EvalJs(user, kRegister));
    EXPECT_TRUE(base::test::RunUntil(
        [&] { return content::EvalJs(user, kControlled).ExtractBool(); }));
    EXPECT_EQ("loaded", content::EvalJs(user, FetchScript("user-sw")));
    EXPECT_TRUE(WaitUntilSeen("user-sw"));
    return user;
  }

  net::EmbeddedTestServer https_{net::EmbeddedTestServer::TYPE_HTTPS};
  std::string dir_;
  std::string extension_id_;

 private:
  base::test::ScopedFeatureList features_;
  raw_ptr<Profile> work_ = nullptr;
  extensions::TestExtensionDir dir_ext_;
};

// Your extensions off: the agent's Work page in the scope of the user's
// service worker isn't controlled by it, reaches no registration and makes
// none, and connects to no shared worker; its dedicated worker runs, in the
// agent's process, uncontrolled. Nothing of it reaches Work's webRequest
// listener, while the user's own Work tab's workers do as before.
IN_PROC_BROWSER_TEST_F(KoanAgentProfileWorkersBrowserTest,
                       AgentPagesUseNoWorkerTheProfilesExtensionsSee) {
  LoadWorkExtension();
  SetHostSwitch(AgentCapability::kExtensions, false);
  content::WebContents* user = UserTabWithServiceWorker();
  ASSERT_TRUE(user);
  EXPECT_EQ("fetched",
            content::EvalJs(user, SharedWorkerScript("user-shared")));
  EXPECT_TRUE(WaitUntilSeen("user-shared-fetch"));
  EXPECT_EQ("fetched",
            content::EvalJs(user, DedicatedWorkerScript("user-dedicated")));
  EXPECT_TRUE(WaitUntilSeen("user-dedicated-fetch"));

  const std::optional<containers::AgentContainer> task = StartWorkTask();
  ASSERT_TRUE(task);
  content::WebContents* agent = AgentTab(*task, Url("agent-nav"));
  ASSERT_TRUE(agent);
  EXPECT_TRUE(containers::HasAgentProcessesWithoutExtensions(agent));

  // Not controlled: neither its navigation nor its fetches go through the
  // user's service worker.
  EXPECT_EQ(false, content::EvalJs(agent, kControlled));
  EXPECT_EQ("loaded", content::EvalJs(agent, FetchScript("agent-fetch")));
  EXPECT_EQ("error", content::EvalJs(agent, kGetRegistration));
  EXPECT_EQ("error", content::EvalJs(agent, kRegister));
  EXPECT_EQ("error",
            content::EvalJs(agent, SharedWorkerScript("agent-shared")));
  EXPECT_EQ("fetched",
            content::EvalJs(agent, DedicatedWorkerScript("agent-dedicated")));
  // After a reload too.
  ASSERT_TRUE(content::NavigateToURL(agent, Url("agent-again")));
  EXPECT_EQ(false, content::EvalJs(agent, kControlled));

  // The user's tab, after all that: what its worker fetches is seen, so what
  // the agent's page did before would have been.
  EXPECT_EQ("loaded", content::EvalJs(user, FetchScript("user-barrier")));
  ASSERT_TRUE(WaitUntilSeen("user-barrier"));
  EXPECT_TRUE(content::EvalJs(user, kControlled).ExtractBool());
  EXPECT_EQ("found", content::EvalJs(user, kGetRegistration));
  EXPECT_FALSE(Has("seen", "agent-"));
}

// Your extensions on: the agent's Work page uses the user's service worker as
// the user's own tab does, and Work's extension sees its fetches.
IN_PROC_BROWSER_TEST_F(KoanAgentProfileWorkersBrowserTest,
                       AgentPagesUseWorkersWithExtensionsOn) {
  LoadWorkExtension();
  SetHostSwitch(AgentCapability::kExtensions, true);
  content::WebContents* user = UserTabWithServiceWorker();
  ASSERT_TRUE(user);

  const std::optional<containers::AgentContainer> task = StartWorkTask();
  ASSERT_TRUE(task);
  content::WebContents* agent = AgentTab(*task, Url("agent-on-nav"));
  ASSERT_TRUE(agent);
  EXPECT_FALSE(containers::HasAgentProcessesWithoutExtensions(agent));
  EXPECT_TRUE(content::EvalJs(agent, kControlled).ExtractBool());
  EXPECT_EQ("found", content::EvalJs(agent, kGetRegistration));
  EXPECT_EQ("loaded", content::EvalJs(agent, FetchScript("agent-on-fetch")));
  EXPECT_TRUE(WaitUntilSeen("agent-on-fetch"));
  EXPECT_EQ("fetched",
            content::EvalJs(agent, SharedWorkerScript("agent-on-shared")));
  EXPECT_TRUE(WaitUntilSeen("agent-on-shared-fetch"));
}

// Your extensions off: Work's extension with the tabs permission doesn't list
// the agent's Work tab or its Space (tabs.query, windows.getAll, tabGroups),
// can't get it by id, and gets none of its events, from onCreated to
// onRemoved. The user's own Work tab is listed and evented as before.
IN_PROC_BROWSER_TEST_F(KoanAgentProfileWorkersBrowserTest,
                       TabsApiLeavesOutTheAgentsTabsWithExtensionsOff) {
  LoadWorkExtension();
  SetHostSwitch(AgentCapability::kExtensions, false);
  const std::optional<containers::AgentContainer> task = StartWorkTask();
  ASSERT_TRUE(task);
  content::WebContents* agent = AgentTab(*task, Url("agent-tab"));
  ASSERT_TRUE(agent);
  ASSERT_TRUE(content::NavigateToURL(agent, Url("agent-tab-again")));
  content::WebContents* user = UserWorkTab(Url("user-tab"));
  ASSERT_TRUE(user);
  const std::string agent_id = IdText(agent);
  const std::string user_id = IdText(user);

  EXPECT_TRUE(base::test::RunUntil(
      [&] { return Has("tabEvents", "created:" + user_id); }));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return Has("tabEvents", "updated:" + user_id); }));

  const std::string tabs = QueriedTabs();
  EXPECT_NE(std::string::npos, tabs.find(user_id)) << tabs;
  EXPECT_EQ(std::string::npos, tabs.find(agent_id)) << tabs;
  EXPECT_EQ(std::string::npos, tabs.find("agent-tab")) << tabs;
  const std::string windows = PopulatedWindows();
  EXPECT_NE(std::string::npos, windows.find(user_id)) << windows;
  EXPECT_EQ(std::string::npos, windows.find(agent_id)) << windows;
  EXPECT_EQ(std::string::npos, QueriedGroups().find("Work job"));
  EXPECT_EQ("found", GetTab(user));
  EXPECT_EQ("error", GetTab(agent));

  // Ending the task closes the agent's tab; then the user closes theirs.
  containers::EndAgentContainer(work(), task->id);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return containers::GetContainerTabs(work(), task->id).empty(); }));
  user->Close();
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return Has("tabEvents", "removed:" + user_id); }));
  EXPECT_FALSE(Has("tabEvents", agent_id));
  EXPECT_FALSE(Has("tabEvents", "agent-tab"));
  EXPECT_FALSE(Has("tabEvents", "Work job"));
}

// Your extensions off, an agent's Work tab between two of the user's Work
// tabs leaves no gap in the indexes Work's extension sees, no index it
// passes names it (tabs.query({index}), tabs.highlight), and tabs.move by
// index places a tab among the user's tabs, never next to it in its Space.
IN_PROC_BROWSER_TEST_F(KoanAgentProfileWorkersBrowserTest,
                       TabIndexesLeaveOutTheAgentsTabsWithExtensionsOff) {
  LoadWorkExtension();
  SetHostSwitch(AgentCapability::kExtensions, false);
  TabStripModel* model = browser()->GetTabStripModel();
  KoanWorkspaceController* spaces = GetSpaces(browser());
  ASSERT_TRUE(spaces);
  const auto space_of = [](content::WebContents* contents)
      -> std::optional<tab_groups::TabGroupId> {
    tabs::TabInterface* tab =
        tabs::TabInterface::MaybeGetFromContents(contents);
    return tab ? tab->GetGroup() : std::nullopt;
  };
  const auto index_of = [&](content::WebContents* contents) {
    return model->GetIndexOfWebContents(contents);
  };

  // Office (u0 u1), the agent's Space, Studio (u2): all Work's.
  content::WebContents* u0 = UserWorkTab(Url("u0"));
  content::WebContents* u1 = UserWorkTab(Url("u1"));
  ASSERT_TRUE(u0 && u1);
  const std::optional<tab_groups::TabGroupId> office = space_of(u0);
  ASSERT_TRUE(office);
  ASSERT_EQ(office, space_of(u1));
  const std::optional<containers::AgentContainer> task = StartWorkTask();
  ASSERT_TRUE(task);
  content::WebContents* agent = AgentTab(*task, Url("agent-index"));
  ASSERT_TRUE(agent);
  ASSERT_TRUE(containers::HasAgentProcessesWithoutExtensions(agent));
  const std::optional<tab_groups::TabGroupId> agent_space = space_of(agent);
  ASSERT_TRUE(agent_space);
  ASSERT_TRUE(IsAgentSpace(*agent_space));
  // Studio right after the agent's Space, as the user would make it (a new
  // Space goes after the shown one).
  spaces->SwitchTo(*agent_space);
  ASSERT_EQ(agent_space, spaces->GetActiveSpace());
  const size_t count = spaces->GetSpaces().size();
  spaces->CreateSpace(u"Studio", u"", {}, std::string(), dir_);
  ASSERT_TRUE(WaitForSpaceCount(browser(), count + 1));
  const tab_groups::TabGroupId studio = *spaces->GetActiveSpace();
  NavigateParams params(browser(), Url("u2"), ui::PAGE_TRANSITION_TYPED);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  ui_test_utils::NavigateToURL(&params);
  content::WebContents* u2 = params.navigated_or_inserted_contents;
  ASSERT_TRUE(u2);
  ASSERT_EQ(work(), Profile::FromBrowserContext(u2->GetBrowserContext()));
  ASSERT_EQ(studio, space_of(u2));
  ASSERT_LT(index_of(u1), index_of(agent));
  ASSERT_LT(index_of(agent), index_of(u2));

  const std::string window_id = base::NumberToString(
      extensions::ExtensionTabUtil::GetWindowId(browser()));
  const auto listed = [&] {
    return RunInBackground("chrome.tabs.query({windowId: " + window_id +
                           "}).then((tabs) => tabs.map((t) => t.index + ':' + "
                           "(t.url || t.pendingUrl).split('?')[1]).join(','))");
  };
  const auto index_from_get = [&](content::WebContents* contents) {
    return RunInBackground(base::StrCat(
        {"chrome.tabs.get(",
         base::NumberToString(extensions::ExtensionTabUtil::GetTabId(contents)),
         ").then((t) => t.index)"}));
  };
  const auto move = [&](content::WebContents* contents, int index) {
    return RunInBackground(base::StrCat(
        {"chrome.tabs.move(",
         base::NumberToString(extensions::ExtensionTabUtil::GetTabId(contents)),
         ", {index: ", base::NumberToString(index),
         "}).then((t) => t.index, (e) => 'error: ' + e.message)"}));
  };
  const auto highlight = [&](int index) {
    return RunInBackground(
        "chrome.tabs.highlight({windowId: " + window_id + ", tabs: [" +
        base::NumberToString(index) +
        "]}).then(() => 'highlighted', (e) => 'error: ' + e.message)");
  };

  // Contiguous: the agent's tab counts for nothing.
  EXPECT_EQ("0:u0,1:u1,2:u2", listed());
  EXPECT_EQ("2", index_from_get(u2));
  // No index names it.
  EXPECT_EQ("u2", RunInBackground(
                      "chrome.tabs.query({windowId: " + window_id +
                      ", index: 2}).then((tabs) => tabs.map((t) => "
                      "(t.url || t.pendingUrl).split('?')[1]).join(','))"));
  EXPECT_EQ("", RunInBackground("chrome.tabs.query({windowId: " + window_id +
                                ", index: 3}).then((tabs) => tabs.map((t) => "
                                "t.id).join(','))"));
  EXPECT_EQ("highlighted", highlight(2));
  EXPECT_EQ(u2, model->GetActiveWebContents());
  EXPECT_EQ("error: No tab at index: 3.", highlight(3));
  EXPECT_EQ(u2, model->GetActiveWebContents());

  // tabs.move by index places a tab next to a tab the extension sees, in
  // that tab's Space, never in the agent's: after Work's last tab (past the
  // agent's Space, into Studio), before u2 (Studio, not the end of Office
  // nor the agent's Space), before u0 (Office), clamped past the end.
  EXPECT_EQ("2", move(u1, 2));
  EXPECT_EQ(studio, space_of(u1));
  EXPECT_LT(index_of(agent), index_of(u2));
  EXPECT_LT(index_of(u2), index_of(u1));
  EXPECT_EQ("0:u0,1:u2,2:u1", listed());
  EXPECT_EQ("1", move(u1, 1));
  EXPECT_EQ(studio, space_of(u1));
  EXPECT_LT(index_of(agent), index_of(u1));
  EXPECT_LT(index_of(u1), index_of(u2));
  EXPECT_EQ("0:u0,1:u1,2:u2", listed());
  EXPECT_EQ("0", move(u1, 0));
  EXPECT_EQ(office, space_of(u1));
  EXPECT_LT(index_of(u1), index_of(u0));
  EXPECT_EQ("0:u1,1:u0,2:u2", listed());
  EXPECT_EQ("2", move(u1, 50));
  EXPECT_EQ(studio, space_of(u1));
  EXPECT_EQ("0:u0,1:u2,2:u1", listed());

  // The agent's tab and Space are untouched: one tab, its own.
  EXPECT_EQ(agent_space, space_of(agent));
  EXPECT_EQ(
      1u, model->group_model()->GetTabGroup(*agent_space)->ListTabs().length());
  EXPECT_EQ("error", GetTab(agent));

  containers::EndAgentContainer(work(), task->id);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return containers::GetContainerTabs(work(), task->id).empty(); }));
}

// Your extensions on: the agent's Work tab is listed and evented as the
// user's.
IN_PROC_BROWSER_TEST_F(KoanAgentProfileWorkersBrowserTest,
                       TabsApiListsTheAgentsTabsWithExtensionsOn) {
  LoadWorkExtension();
  SetHostSwitch(AgentCapability::kExtensions, true);
  const std::optional<containers::AgentContainer> task = StartWorkTask();
  ASSERT_TRUE(task);
  content::WebContents* agent = AgentTab(*task, Url("agent-on-tab"));
  ASSERT_TRUE(agent);
  const std::string agent_id = IdText(agent);
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return Has("tabEvents", "updated:" + agent_id); }));
  EXPECT_NE(std::string::npos, QueriedTabs().find(agent_id));
  EXPECT_NE(std::string::npos, QueriedGroups().find("Work job"));
  EXPECT_EQ("found", GetTab(agent));
}

class KoanAgentProfileWorkersFlagOffBrowserTest : public InProcessBrowserTest {
 public:
  KoanAgentProfileWorkersFlagOffBrowserTest() {
    features_.InitAndDisableFeature(features::kKoanRealProfiles);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    https_.SetSSLConfig(net::EmbeddedTestServer::CERT_TEST_NAMES);
    https_.RegisterRequestHandler(base::BindRepeating(&ServeSite));
    ASSERT_TRUE(https_.Start());
  }

 protected:
  net::EmbeddedTestServer https_{net::EmbeddedTestServer::TYPE_HTTPS};

 private:
  base::test::ScopedFeatureList features_;
};

// Flag off: an agent's tab in the user's partition with Your extensions off
// shares the user's processes and uses service workers as before.
IN_PROC_BROWSER_TEST_F(KoanAgentProfileWorkersFlagOffBrowserTest,
                       NothingChanges) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  Profile* profile = browser()->GetProfile();
  profile->GetPrefs()->SetBoolean(
      containers::AgentAccessPref(AgentCapability::kExtensions), false);

  base::test::TestFuture<containers::AgentContainerResult> started;
  containers::StartAgentContainer(
      profile, {.mode = containers::AgentMode::kUserPartition},
      started.GetCallback());
  ASSERT_TRUE(started.Get().has_value());
  content::WebContents* tab = containers::OpenAgentTab(
      profile, started.Get()->id,
      https_.GetURL("a.test", "/koan/page.html?agent"));
  ASSERT_TRUE(tab);
  ASSERT_TRUE(content::WaitForLoadStop(tab));
  EXPECT_FALSE(containers::HasAgentProcesses(tab));
  EXPECT_FALSE(containers::HasAgentProcessesWithoutExtensions(tab));
  EXPECT_EQ("ok", content::EvalJs(tab, kRegister));
  EXPECT_EQ("found", content::EvalJs(tab, kGetRegistration));
  EXPECT_EQ("fetched", content::EvalJs(tab, SharedWorkerScript("flag-off")));
  containers::EndAgentContainer(profile, started.Get()->id);
}

}  // namespace

}  // namespace koan
