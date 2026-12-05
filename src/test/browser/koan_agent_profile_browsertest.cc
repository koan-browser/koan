// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// Agent tabs in one of the user's real profiles (#760, tracker #742,
// .agent/notes/upstream/real-profiles.md "Agent tabs in a real profile").
// With features::kKoanRealProfiles on, an agent the user granted their Work
// profile opens tabs of Work (`koan open --saved Work`): Work's logins, the
// host's "What agents can use" switches, and renderer processes no tab of
// the user's shares, so that Your extensions decides whether Work's
// extensions run there (content scripts, webRequest, messaging) while the
// user's own Work tabs keep them. Flag off, nothing changes.

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>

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
#include "chrome/browser/file_system_access/chrome_file_system_access_permission_context.h"
#include "chrome/browser/file_system_access/file_system_access_permission_context_factory.h"
#include "chrome/browser/password_manager/chrome_password_manager_client.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/resource_coordinator/lifecycle_unit_state.mojom.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_external.h"
#include "chrome/browser/ui/autofill/chrome_autofill_client.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "extensions/browser/background_script_executor.h"
#include "extensions/common/extension.h"
#include "extensions/test/extension_test_message_listener.h"
#include "extensions/test/test_extension_dir.h"
#include "koan/browser/agent/koan_agent_tab_hooks.h"
#include "koan/browser/containers/koan_agent_access.h"
#include "koan/browser/containers/koan_agent_containers.h"
#include "koan/browser/containers/koan_container_grants.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_profile_windows.h"
#include "koan/browser/ui/views/koan_space_profiles.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace koan {

namespace {

using containers::AgentCapability;

// Work's extension: a content script in every frame that marks the page,
// messages the background and answers its messages; a webRequest listener
// and a runtime.onMessage listener that keep what they get.
constexpr char kManifest[] = R"({
  "name": "Koan agent profile test",
  "version": "1",
  "manifest_version": 3,
  "permissions": ["webRequest", "scripting", "tabs"],
  "host_permissions": ["<all_urls>"],
  "background": {"service_worker": "background.js"},
  "content_scripts": [{
    "matches": ["<all_urls>"],
    "js": ["content.js"],
    "all_frames": true,
    "run_at": "document_end"
  }]
})";
constexpr char kBackground[] = R"(
  self.seen = [];
  self.messages = [];
  chrome.webRequest.onBeforeRequest.addListener(
      (details) => { self.seen.push(details.url); }, {urls: ['<all_urls>']});
  chrome.runtime.onMessage.addListener(
      (message) => { self.messages.push(message.page); });
  chrome.test.sendMessage('ready');
)";
constexpr char kContentScript[] = R"(
  document.documentElement.dataset.koanExtension = 'injected';
  chrome.runtime.sendMessage({page: location.href});
  chrome.runtime.onMessage.addListener((message, sender, reply) => {
    reply('pong');
  });
)";

constexpr char kClient[] = "0123456789abcdef0123456789abcdef";

content::RenderProcessHost* ProcessOf(content::WebContents* contents) {
  return contents->GetPrimaryMainFrame()->GetProcess();
}

std::optional<tab_groups::TabGroupId> SpaceOf(content::WebContents* contents) {
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(contents);
  return tab ? tab->GetGroup() : std::nullopt;
}

class KoanAgentProfileBrowserTest : public InProcessBrowserTest {
 public:
  KoanAgentProfileBrowserTest() {
    features_.InitAndEnableFeature(features::kKoanRealProfiles);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(embedded_test_server()->Start());
    ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
    const std::optional<std::string> dir = CreateSpaceProfile(host(), u"Work");
    ASSERT_TRUE(dir);
    dir_ = *dir;
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return real_profiles::GetLoadedProfile(dir_) != nullptr; }));
    work_ = real_profiles::GetLoadedProfile(dir_);
  }

  void TearDownOnMainThread() override {
    containers::ContainerGrants::Get().Clear();
    work_ = nullptr;
    InProcessBrowserTest::TearDownOnMainThread();
  }

 protected:
  Profile* host() { return browser()->GetProfile(); }
  Profile* work() { return work_; }
  GURL Url(const std::string& site, const std::string& query) {
    return embedded_test_server()->GetURL(site, "/title1.html?" + query);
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
      EXPECT_EQ(work(), tab->GetBrowserContext());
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
    }
    return tab;
  }

  void LoadWorkExtension() {
    dir_ext_.WriteManifest(kManifest);
    dir_ext_.WriteFile(FILE_PATH_LITERAL("background.js"), kBackground);
    dir_ext_.WriteFile(FILE_PATH_LITERAL("content.js"), kContentScript);
    ExtensionTestMessageListener ready("ready");
    scoped_refptr<const extensions::Extension> extension =
        extensions::ChromeTestExtensionLoader(work()).LoadExtension(
            dir_ext_.UnpackedPath());
    ASSERT_TRUE(extension);
    extension_id_ = extension->id();
    ASSERT_TRUE(ready.WaitUntilSatisfied());
  }

  base::Value RunInBackground(const std::string& script) {
    return extensions::BackgroundScriptExecutor::ExecuteScript(
        work(), extension_id_, script,
        extensions::BackgroundScriptExecutor::ResultCapture::kSendScriptResult);
  }

  // Whether `list` (self.seen: webRequest; self.messages: the content
  // script's messages) has an entry with `marker`.
  bool Has(const std::string& list, const std::string& marker) {
    return RunInBackground(
               base::StrCat({"chrome.test.sendScriptResult(self.", list,
                             ".some(u => u.includes('", marker, "')));"}))
        .GetIfBool()
        .value_or(false);
  }

  // The extension's content script ran in the page.
  bool Injected(content::RenderFrameHost* frame) {
    return content::EvalJs(frame,
                           "document.documentElement.dataset.koanExtension "
                           "|| 'none'")
               .ExtractString() == "injected";
  }

  // What chrome.tabs.sendMessage() to the tab gives the extension: "pong"
  // (its content script answered) or "error".
  std::string SendToTab(content::WebContents* contents) {
    const std::string id =
        base::NumberToString(extensions::ExtensionTabUtil::GetTabId(contents));
    base::Value result = RunInBackground(base::StrCat(
        {"chrome.tabs.sendMessage(", id,
         ", 'ping').then((reply) => chrome.test.sendScriptResult(reply),"
         " () => chrome.test.sendScriptResult('error'));"}));
    return result.is_string() ? result.GetString() : std::string();
  }

  // What chrome.scripting.executeScript() into the tab gives: "ok" or
  // "error".
  std::string ExecuteScript(content::WebContents* contents) {
    const std::string id =
        base::NumberToString(extensions::ExtensionTabUtil::GetTabId(contents));
    base::Value result = RunInBackground(base::StrCat(
        {"chrome.scripting.executeScript({target: {tabId: ", id,
         "}, func: () => 1}).then(() => chrome.test.sendScriptResult('ok'),"
         " () => chrome.test.sendScriptResult('error'));"}));
    return result.is_string() ? result.GetString() : std::string();
  }

  // Adds an iframe of `url` to the page and waits for it.
  content::RenderFrameHost* AddFrame(content::WebContents* contents,
                                     const GURL& url) {
    EXPECT_TRUE(content::ExecJs(
        contents,
        base::StrCat({"new Promise((resolve) => {"
                      "  const frame = document.createElement('iframe');"
                      "  frame.onload = () => resolve(true);"
                      "  frame.src = '",
                      url.spec(),
                      "';"
                      "  document.body.appendChild(frame);"
                      "})"})));
    return content::ChildFrameAt(contents->GetPrimaryMainFrame(), 0);
  }

  std::string dir_;
  std::string extension_id_;

 private:
  base::test::ScopedFeatureList features_;
  raw_ptr<Profile> work_ = nullptr;
  extensions::TestExtensionDir dir_ext_;
};

// `koan open --saved Work`: only with the user's grant, Your logins on and
// strict mode off; then a tab of Work, the agent's own, in an agent Space of
// Work in the host's window, in the background, with processes of its own.
// The user's own Work tabs never land in the agent's Space; ending the task
// closes its tabs.
IN_PROC_BROWSER_TEST_F(KoanAgentProfileBrowserTest,
                       SavedProfileNeedsAGrantAndOpensTabsOfTheProfile) {
  agent::AgentTabOpener* opener = agent::GetAgentTabOpener();
  ASSERT_TRUE(opener);
  content::WebContents* active =
      browser()->tab_strip_model()->GetActiveWebContents();
  auto open = [&](const std::string& task) {
    base::test::TestFuture<content::WebContents*> opened;
    opener->OpenAgentTab({.client_id = kClient,
                          .task = task,
                          .saved_container = "Work",
                          .url = Url("a.test", task)},
                         opened.GetCallback());
    return opened.Get();
  };

  // No grant.
  EXPECT_FALSE(open("no-grant"));
  // A grant, but Your logins off, or strict mode on.
  containers::ContainerGrants::Get().Set({.id = kClient, .label = "Agent"},
                                         containers::ProfileGrantId(dir_),
                                         true);
  SetHostSwitch(AgentCapability::kLogins, false);
  EXPECT_FALSE(open("logins-off"));
  SetHostSwitch(AgentCapability::kLogins, true);
  host()->GetPrefs()->SetBoolean(prefs::kAgentControlStrict, true);
  EXPECT_FALSE(open("strict"));
  host()->GetPrefs()->SetBoolean(prefs::kAgentControlStrict, false);

  content::WebContents* tab = open("granted");
  ASSERT_TRUE(tab);
  ASSERT_TRUE(content::WaitForLoadStop(tab));
  EXPECT_EQ(work(), tab->GetBrowserContext());
  EXPECT_TRUE(containers::IsAgentTab(tab));
  EXPECT_TRUE(containers::HasAgentProcesses(tab));
  EXPECT_TRUE(containers::IsAgentTabProcess(ProcessOf(tab)));
  EXPECT_FALSE(containers::AllowsPrerender(*tab));
  EXPECT_EQ(active, browser()->tab_strip_model()->GetActiveWebContents());
  const std::optional<tab_groups::TabGroupId> space = SpaceOf(tab);
  ASSERT_TRUE(space);
  EXPECT_TRUE(IsAgentSpace(*space));
  EXPECT_EQ(dir_, GetSpaces(browser())->GetSpaceProfile(*space));

  // The user's own Work tab goes to a Space of Work of the user's.
  content::WebContents* user = UserWorkTab(Url("a.test", "user"));
  ASSERT_TRUE(user);
  ASSERT_TRUE(SpaceOf(user));
  EXPECT_NE(space, SpaceOf(user));
  EXPECT_FALSE(IsAgentSpace(*SpaceOf(user)));
  EXPECT_NE(ProcessOf(tab), ProcessOf(user));

  const std::optional<containers::ContainerId> task =
      containers::ContainerOf(tab);
  ASSERT_TRUE(task);
  ASSERT_EQ(1u, containers::GetContainerTabs(work(), *task).size());
  containers::EndAgentTask(kClient, "granted");
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return containers::GetContainerTabs(work(), *task).empty(); }));
  EXPECT_EQ(work(), user->GetBrowserContext());
}

// Your extensions off: Work's extension runs nowhere in the agent's Work tab
// (no content script, so no messaging either way; no webRequest; its tab id
// blocked), and as usual in the user's own Work tab.
IN_PROC_BROWSER_TEST_F(KoanAgentProfileBrowserTest,
                       ExtensionsOffInAnAgentTabOfTheProfile) {
  LoadWorkExtension();
  SetHostSwitch(AgentCapability::kExtensions, false);
  // Work's own switch stays on (its default): the host's decides.
  ASSERT_TRUE(
      containers::AgentMay(work()->GetPrefs(), AgentCapability::kExtensions));
  ASSERT_FALSE(
      containers::AgentMay(static_cast<content::BrowserContext*>(work()),
                           AgentCapability::kExtensions));

  const std::optional<containers::AgentContainer> task = StartWorkTask();
  ASSERT_TRUE(task);
  content::WebContents* agent = AgentTab(*task, Url("a.test", "agent-off"));
  ASSERT_TRUE(agent);
  content::WebContents* user = UserWorkTab(Url("a.test", "user-off"));
  ASSERT_TRUE(user);

  EXPECT_TRUE(Injected(user->GetPrimaryMainFrame()));
  EXPECT_TRUE(
      base::test::RunUntil([&] { return Has("messages", "user-off"); }));
  EXPECT_TRUE(Has("seen", "user-off"));
  // Tab ids (tabs.sendMessage, scripting.executeScript) reach Work's tabs
  // in the host's window (#754), and are blocked per tab for the agent's.
  EXPECT_FALSE(containers::BlocksAgent(user, AgentCapability::kExtensions));
  EXPECT_EQ("pong", SendToTab(user));
  EXPECT_EQ("ok", ExecuteScript(user));

  EXPECT_FALSE(Injected(agent->GetPrimaryMainFrame()));
  EXPECT_FALSE(Has("messages", "agent-off"));
  EXPECT_FALSE(Has("seen", "agent-off"));
  EXPECT_TRUE(containers::BlocksAgent(agent, AgentCapability::kExtensions));
  EXPECT_EQ("error", SendToTab(agent));
  EXPECT_EQ("error", ExecuteScript(agent));

  // A subresource, a cross-site frame and a page after a cross-site
  // navigation (a new BrowsingInstance) stay out of reach too.
  EXPECT_EQ("loaded", content::EvalJs(agent,
                                      "fetch('/title2.html?agent-fetch').then("
                                      "() => 'loaded', () => 'error')"));
  EXPECT_FALSE(Has("seen", "agent-fetch"));
  content::RenderFrameHost* frame =
      AddFrame(agent, Url("c.test", "agent-frame"));
  ASSERT_TRUE(frame);
  EXPECT_FALSE(Injected(frame));
  EXPECT_FALSE(Has("seen", "agent-frame"));
  ASSERT_TRUE(content::NavigateToURL(agent, Url("b.test", "agent-cross")));
  EXPECT_FALSE(Injected(agent->GetPrimaryMainFrame()));
  EXPECT_FALSE(Has("seen", "agent-cross"));
  EXPECT_FALSE(Has("messages", "agent"));

  // The user's tab, loaded after all that, still has it.
  ASSERT_TRUE(content::NavigateToURL(user, Url("b.test", "user-again")));
  EXPECT_TRUE(Injected(user->GetPrimaryMainFrame()));
  EXPECT_TRUE(
      base::test::RunUntil([&] { return Has("messages", "user-again"); }));
}

// Your extensions on: the agent's Work tab gets Work's extension as the
// user's tab does, still in processes of its own.
IN_PROC_BROWSER_TEST_F(KoanAgentProfileBrowserTest,
                       ExtensionsOnInAnAgentTabOfTheProfile) {
  LoadWorkExtension();
  SetHostSwitch(AgentCapability::kExtensions, true);
  const std::optional<containers::AgentContainer> task = StartWorkTask();
  ASSERT_TRUE(task);
  content::WebContents* agent = AgentTab(*task, Url("a.test", "agent-on"));
  ASSERT_TRUE(agent);
  content::WebContents* user = UserWorkTab(Url("a.test", "user-on"));
  ASSERT_TRUE(user);

  EXPECT_TRUE(containers::IsAgentTabProcess(ProcessOf(agent)));
  EXPECT_NE(ProcessOf(agent), ProcessOf(user));
  EXPECT_TRUE(Injected(agent->GetPrimaryMainFrame()));
  EXPECT_TRUE(
      base::test::RunUntil([&] { return Has("messages", "agent-on"); }));
  EXPECT_TRUE(Has("seen", "agent-on"));
  EXPECT_FALSE(containers::BlocksAgent(agent, AgentCapability::kExtensions));
  EXPECT_EQ("pong", SendToTab(agent));
  EXPECT_EQ("ok", ExecuteScript(agent));
  EXPECT_TRUE(Injected(user->GetPrimaryMainFrame()));
  EXPECT_TRUE(base::test::RunUntil([&] { return Has("messages", "user-on"); }));
}

// Your extensions changed during a task: the agent's tabs made after it get
// the new choice, in processes of their own, never a same-site process its
// earlier tab started under the old one (found in the PR's hands-on test).
IN_PROC_BROWSER_TEST_F(KoanAgentProfileBrowserTest,
                       ChangingYourExtensionsAppliesToTheAgentsNewTabs) {
  LoadWorkExtension();
  SetHostSwitch(AgentCapability::kExtensions, false);
  const std::optional<containers::AgentContainer> task = StartWorkTask();
  ASSERT_TRUE(task);
  content::WebContents* off = AgentTab(*task, Url("a.test", "first-off"));
  ASSERT_TRUE(off);
  EXPECT_FALSE(Injected(off->GetPrimaryMainFrame()));

  SetHostSwitch(AgentCapability::kExtensions, true);
  content::WebContents* on = AgentTab(*task, Url("a.test", "then-on"));
  ASSERT_TRUE(on);
  EXPECT_NE(ProcessOf(off), ProcessOf(on));
  EXPECT_TRUE(Injected(on->GetPrimaryMainFrame()));
  EXPECT_TRUE(base::test::RunUntil([&] { return Has("messages", "then-on"); }));
  // The earlier tab keeps what it started with, also on its next page.
  ASSERT_TRUE(content::NavigateToURL(off, Url("a.test", "off-again")));
  EXPECT_FALSE(Injected(off->GetPrimaryMainFrame()));

  SetHostSwitch(AgentCapability::kExtensions, false);
  content::WebContents* off2 = AgentTab(*task, Url("a.test", "off-later"));
  ASSERT_TRUE(off2);
  EXPECT_NE(ProcessOf(on), ProcessOf(off2));
  EXPECT_FALSE(Injected(off2->GetPrimaryMainFrame()));
  EXPECT_FALSE(Has("seen", "off-later"));
  EXPECT_FALSE(Has("messages", "off-later"));
}

// No renderer process is ever shared between the agent's Work tabs and the
// user's, even with one process allowed (which makes content reuse every
// suitable one): same site, a cross-site frame, a cross-site navigation, a
// noopener window, a link opened in a new tab, and a discarded tab's
// replacement all stay in the agent's own processes, and are the agent's.
IN_PROC_BROWSER_TEST_F(KoanAgentProfileBrowserTest,
                       AgentTabsShareNoProcessWithTheUsers) {
  content::RenderProcessHost::SetMaxRendererProcessCount(1);
  content::WebContents* user_a = UserWorkTab(Url("a.test", "user-a"));
  content::WebContents* user_b = UserWorkTab(Url("b.test", "user-b"));
  ASSERT_TRUE(user_a && user_b);
  const std::optional<containers::AgentContainer> task = StartWorkTask();
  ASSERT_TRUE(task);
  content::WebContents* agent = AgentTab(*task, Url("a.test", "agent-a"));
  ASSERT_TRUE(agent);
  content::WebContents* agent2 = AgentTab(*task, Url("a.test", "agent-a2"));
  ASSERT_TRUE(agent2);

  auto is_agents = [&](content::RenderProcessHost* process) {
    return containers::IsAgentTabProcess(process) &&
           process != ProcessOf(user_a) && process != ProcessOf(user_b);
  };
  EXPECT_FALSE(containers::IsAgentTabProcess(ProcessOf(user_a)));
  EXPECT_FALSE(containers::IsAgentTabProcess(ProcessOf(user_b)));
  EXPECT_TRUE(is_agents(ProcessOf(agent)));
  EXPECT_TRUE(is_agents(ProcessOf(agent2)));

  // A cross-site frame.
  content::RenderFrameHost* frame = AddFrame(agent, Url("b.test", "frame"));
  ASSERT_TRUE(frame);
  EXPECT_TRUE(is_agents(frame->GetProcess()));

  // A cross-site navigation: a new BrowsingInstance, still the agent's.
  ASSERT_TRUE(content::NavigateToURL(agent2, Url("b.test", "agent-b")));
  EXPECT_TRUE(containers::HasAgentProcesses(agent2));
  EXPECT_TRUE(is_agents(ProcessOf(agent2)));

  // window.open(..., 'noopener'): a new BrowsingInstance in a new tab.
  content::WebContentsAddedObserver added;
  ASSERT_TRUE(content::ExecJs(
      agent, base::StrCat({"window.open('", Url("b.test", "popup").spec(),
                           "', '_blank', 'noopener');"})));
  content::WebContents* popup = added.GetWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(popup));
  EXPECT_EQ(work(), popup->GetBrowserContext());
  EXPECT_TRUE(containers::IsAgentTab(popup));
  EXPECT_TRUE(containers::HasAgentProcesses(popup));
  EXPECT_TRUE(is_agents(ProcessOf(popup)));

  // A link opened in a new background tab (Cmd-click, the context menu).
  NavigateParams params(browser(), Url("a.test", "link"),
                        ui::PAGE_TRANSITION_LINK);
  params.disposition = WindowOpenDisposition::kNewBackgroundTab;
  params.source_contents = agent;
  params.source_site_instance = agent->GetPrimaryMainFrame()->GetSiteInstance();
  params.initiator_origin =
      agent->GetPrimaryMainFrame()->GetLastCommittedOrigin();
  Navigate(&params);
  content::WebContents* link = params.navigated_or_inserted_contents;
  ASSERT_TRUE(link);
  ASSERT_TRUE(content::WaitForLoadStop(link));
  EXPECT_EQ(work(), link->GetBrowserContext());
  EXPECT_TRUE(containers::IsAgentTab(link));
  EXPECT_TRUE(containers::HasAgentProcesses(link));
  EXPECT_TRUE(is_agents(ProcessOf(link)));

  // A discarded agent tab comes back in processes of its own.
  tabs::TabHandle handle =
      tabs::TabInterface::GetFromContents(agent)->GetHandle();
  auto* unit =
      resource_coordinator::TabLifecycleUnitExternal::FromWebContents(agent);
  ASSERT_TRUE(unit);
  ASSERT_TRUE(unit->DiscardTab(::mojom::LifecycleUnitDiscardReason::URGENT));
  ASSERT_TRUE(handle.Get());
  content::WebContents* replaced = handle.Get()->GetContents();
  ASSERT_TRUE(replaced->WasDiscarded());
  EXPECT_EQ(work(), replaced->GetBrowserContext());
  EXPECT_TRUE(containers::IsAgentTab(replaced));
  EXPECT_TRUE(containers::HasAgentProcesses(replaced));
  // As it reloads when shown (TabLifecycleUnit::Load()), in the background.
  replaced->GetController().SetNeedsReload();
  replaced->GetController().LoadIfNecessary();
  ASSERT_TRUE(content::WaitForLoadStop(replaced));
  EXPECT_EQ(Url("a.test", "agent-a"), replaced->GetLastCommittedURL());
  EXPECT_TRUE(is_agents(ProcessOf(replaced)));

  // The user's tabs are still the user's.
  ASSERT_TRUE(content::NavigateToURL(user_a, Url("a.test", "user-a2")));
  EXPECT_FALSE(containers::IsAgentTabProcess(ProcessOf(user_a)));
  EXPECT_FALSE(containers::HasAgentProcesses(user_a));
  EXPECT_TRUE(containers::AllowsPrerender(*user_a));
  content::RenderProcessHost::SetMaxRendererProcessCount(0);
}

// The other "What agents can use" switches and the agent blocks hold in an
// agent's Work tab as in one of Default's: the host's switches (Settings),
// not Work's own defaults. Saved passwords and addresses off: no filling;
// History off: no visit in Work's history; no file picker; no permission
// without the user; the take-over limit is the host's.
IN_PROC_BROWSER_TEST_F(KoanAgentProfileBrowserTest,
                       OtherBlocksHoldInAnAgentTabOfTheProfile) {
  SetHostSwitch(AgentCapability::kPasswords, false);
  SetHostSwitch(AgentCapability::kAutofill, false);
  SetHostSwitch(AgentCapability::kHistory, false);
  host()->GetPrefs()->SetBoolean(containers::kAgentLimitTakeOverToSite, true);
  work()->GetPrefs()->SetBoolean(containers::kAgentLimitTakeOverToSite, false);
  EXPECT_TRUE(containers::LimitsTakeOverToSite(
      static_cast<content::BrowserContext*>(work())));
  EXPECT_EQ(host()->GetPrefs(), containers::AgentAccessPrefsOf(work()));
  EXPECT_EQ(host()->GetPrefs(), containers::AgentAccessPrefsOf(host()));

  const std::optional<containers::AgentContainer> task = StartWorkTask();
  ASSERT_TRUE(task);
  const GURL agent_url = Url("a.test", "agent-history");
  content::WebContents* agent = AgentTab(*task, agent_url);
  ASSERT_TRUE(agent);
  const GURL user_url = Url("a.test", "user-history");
  content::WebContents* user = UserWorkTab(user_url);
  ASSERT_TRUE(user);

  const url::Origin origin = url::Origin::Create(agent_url);
  EXPECT_FALSE(
      ChromePasswordManagerClient::FromWebContents(agent)->IsFillingEnabled(
          origin, agent_url));
  EXPECT_TRUE(
      ChromePasswordManagerClient::FromWebContents(user)->IsFillingEnabled(
          origin, user_url));
  EXPECT_FALSE(autofill::ChromeAutofillClient::FromWebContentsForTesting(agent)
                   ->IsAutocompleteEnabled());
  EXPECT_TRUE(autofill::ChromeAutofillClient::FromWebContentsForTesting(user)
                  ->IsAutocompleteEnabled());

  {
    ui_test_utils::HistoryEnumerator history(work());
    EXPECT_TRUE(std::ranges::contains(history.urls(), user_url));
    EXPECT_FALSE(std::ranges::contains(history.urls(), agent_url));
  }

  ChromeFileSystemAccessPermissionContext* files =
      FileSystemAccessPermissionContextFactory::GetForProfile(work());
  ASSERT_TRUE(files);
  EXPECT_FALSE(
      files->CanShowFilePicker(agent->GetPrimaryMainFrame()).has_value());
  EXPECT_TRUE(
      files->CanShowFilePicker(user->GetPrimaryMainFrame()).has_value());

  // A permission request in the agent's background tab is never granted
  // without the user.
  EXPECT_NE("granted",
            content::EvalJs(agent,
                            "Promise.race([Notification.requestPermission(),"
                            " new Promise((r) => setTimeout("
                            " () => r('pending'), 1000))])"));
  EXPECT_NE("granted", content::EvalJs(agent, "Notification.permission"));

  // Switched on in Settings, the agent's tab gets them.
  SetHostSwitch(AgentCapability::kPasswords, true);
  SetHostSwitch(AgentCapability::kAutofill, true);
  EXPECT_TRUE(
      ChromePasswordManagerClient::FromWebContents(agent)->IsFillingEnabled(
          origin, agent_url));
  EXPECT_TRUE(autofill::ChromeAutofillClient::FromWebContentsForTesting(agent)
                  ->IsAutocompleteEnabled());
}

// Settings > Agent Control lists the real profiles to grant, and a saved
// container keeps a name it shares with one.
IN_PROC_BROWSER_TEST_F(KoanAgentProfileBrowserTest, GrantableProfiles) {
  std::vector<containers::GrantableProfile> grantable =
      containers::GetGrantableProfiles(host());
  ASSERT_EQ(1u, grantable.size());
  EXPECT_EQ("Work", grantable[0].name);
  EXPECT_EQ(containers::ProfileGrantId(dir_), grantable[0].grant_id);
  ASSERT_TRUE(containers::CreateSavedAgentContainer(host(), "Work"));
  EXPECT_TRUE(containers::GetGrantableProfiles(host()).empty());
}

class KoanAgentProfileFlagOffBrowserTest : public InProcessBrowserTest {
 public:
  KoanAgentProfileFlagOffBrowserTest() {
    features_.InitAndDisableFeature(features::kKoanRealProfiles);
  }

 private:
  base::test::ScopedFeatureList features_;
};

// Flag off: no profile to grant, no profile task, and an agent tab in the
// user's partition shares the user's processes as before.
IN_PROC_BROWSER_TEST_F(KoanAgentProfileFlagOffBrowserTest, NothingChanges) {
  ASSERT_TRUE(embedded_test_server()->Start());
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  Profile* profile = browser()->GetProfile();
  EXPECT_TRUE(containers::GetGrantableProfiles(profile).empty());
  EXPECT_EQ(profile->GetPrefs(), containers::AgentAccessPrefsOf(profile));

  base::test::TestFuture<containers::AgentContainerResult> refused;
  containers::StartAgentContainer(profile,
                                  {.mode = containers::AgentMode::kProfile},
                                  refused.GetCallback());
  EXPECT_FALSE(refused.Get().has_value());

  base::test::TestFuture<containers::AgentContainerResult> started;
  containers::StartAgentContainer(
      profile, {.mode = containers::AgentMode::kUserPartition},
      started.GetCallback());
  ASSERT_TRUE(started.Get().has_value());
  content::WebContents* tab =
      containers::OpenAgentTab(profile, started.Get()->id,
                               embedded_test_server()->GetURL("/title1.html"));
  ASSERT_TRUE(tab);
  ASSERT_TRUE(content::WaitForLoadStop(tab));
  EXPECT_TRUE(containers::IsAgentTab(tab));
  EXPECT_FALSE(containers::HasAgentProcesses(tab));
  EXPECT_FALSE(containers::IsAgentTabProcess(ProcessOf(tab)));
  EXPECT_TRUE(containers::AllowsPrerender(*tab));
  containers::EndAgentContainer(profile, started.Get()->id);
}

}  // namespace

}  // namespace koan
