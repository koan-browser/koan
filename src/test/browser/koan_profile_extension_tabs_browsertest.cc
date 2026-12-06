// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// The tabs and windows APIs of a real profile's extensions (#754, tracker
// #742, .agent/notes/upstream/real-profiles.md "Extensions' tabs and
// windows"): with features::kKoanRealProfiles on, an extension of Work sees
// the Koan window (the host's) as its own window with only Work's tabs in
// it; the host's extension sees the same window with only the host's tabs.
// Each lists, addresses and hears about its own profile's tabs only, a tab id
// of the other profile fails as a missing tab does, and tabs.create and
// windows.create from Work's background land in a Space of Work. A tab's
// index is its place among the extension's profile's tabs, tabs.move by
// index keeps a tab in its profile's Spaces, a new Space's tabGroups.onCreated
// reaches its profile's extension, and chrome.sessions lists and restores
// the extension's profile's own closed tabs (#796). Both profiles have the
// same extension installed (one id, two installs).

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/values.h"
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "chrome/browser/extensions/extension_tab_util.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/sessions/tab_restore_service_load_waiter.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/sessions/core/tab_restore_types.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "extensions/browser/background_script_executor.h"
#include "extensions/common/extension.h"
#include "extensions/test/extension_test_message_listener.h"
#include "extensions/test/test_extension_dir.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_profile_extension_tabs.h"
#include "koan/browser/ui/views/koan_space_profiles.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace koan {

namespace {

// The tabs, windows, tab groups, scripting and webNavigation APIs, and
// listeners that keep what the tabs and webNavigation events tell.
constexpr char kManifest[] = R"({
  "name": "Koan profile tabs test",
  "version": "1",
  "manifest_version": 3,
  "permissions": ["tabs", "scripting", "webNavigation", "tabGroups",
                  "sessions"],
  "host_permissions": ["<all_urls>"],
  "background": {"service_worker": "background.js"},
  "action": {"default_popup": "popup.html"}
})";
constexpr char kBackground[] = R"(
  self.created = [];
  self.updated = [];
  self.activated = [];
  self.removed = [];
  self.committed = [];
  chrome.tabs.onCreated.addListener((tab) => { self.created.push(tab.id); });
  chrome.tabs.onUpdated.addListener(
      (id, info, tab) => { self.updated.push(id); });
  chrome.tabs.onActivated.addListener(
      (info) => { self.activated.push(info.tabId); });
  chrome.tabs.onRemoved.addListener((id) => { self.removed.push(id); });
  chrome.webNavigation.onCommitted.addListener(
      (details) => { self.committed.push(details.url); });
  self.groupsRemoved = [];
  chrome.tabGroups.onRemoved.addListener(
      (group) => { self.groupsRemoved.push(group.id); });
  self.groupsCreated = [];
  chrome.tabGroups.onCreated.addListener(
      (group) => { self.groupsCreated.push(group.id); });
  self.moved = [];
  chrome.tabs.onMoved.addListener((id, info) => {
    self.moved.push(id + ':' + info.fromIndex + '>' + info.toIndex);
  });
  chrome.test.sendMessage('ready');
)";

Profile* ProfileOf(content::WebContents* contents) {
  return contents ? Profile::FromBrowserContext(contents->GetBrowserContext())
                  : nullptr;
}

// The open windows; `except` left out.
std::vector<BrowserWindowInterface*> Windows(
    BrowserWindowInterface* except = nullptr) {
  std::vector<BrowserWindowInterface*> windows;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* window) {
        if (window != except) {
          windows.push_back(window);
        }
        return true;
      });
  return windows;
}

int TabIdOf(content::WebContents* contents) {
  return extensions::ExtensionTabUtil::GetTabId(contents);
}

class KoanProfileExtensionTabsBrowserTest : public InProcessBrowserTest {
 public:
  KoanProfileExtensionTabsBrowserTest() {
    features_.InitAndEnableFeature(features::kKoanRealProfiles);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
    ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
    spaces_ = GetSpaces(browser());
    ASSERT_TRUE(spaces_);
    default_space_ = spaces_->GetSpaces()[0].id;
    work_dir_ = NewProfile(u"Work");
    ASSERT_FALSE(work_dir_.empty());
    work_ = real_profiles::GetLoadedProfile(work_dir_);
    spaces_->CreateSpace(u"Office", u"", {}, std::string(), work_dir_);
    ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
    office_ = *spaces_->GetActiveSpace();
    ASSERT_NE(office_, default_space_);

    // The same extension in both profiles.
    dir_.WriteManifest(kManifest);
    dir_.WriteFile(FILE_PATH_LITERAL("background.js"), kBackground);
    dir_.WriteFile(FILE_PATH_LITERAL("popup.html"), "<title>Popup</title>");
    ASSERT_NO_FATAL_FAILURE(LoadExtensionInto(host()));
    ASSERT_NO_FATAL_FAILURE(LoadExtensionInto(work()));
  }

 protected:
  Profile* host() { return browser()->GetProfile(); }
  Profile* work() { return work_; }
  TabStripModel* tabs() { return browser()->GetTabStripModel(); }

  // New Profile in Settings; returns its folder once it has loaded.
  std::string NewProfile(const std::u16string& name) {
    const std::optional<std::string> dir = CreateSpaceProfile(host(), name);
    if (!dir || !base::test::RunUntil([&] {
          return real_profiles::GetLoadedProfile(*dir) != nullptr;
        })) {
      return std::string();
    }
    return *dir;
  }

  void LoadExtensionInto(Profile* profile) {
    ExtensionTestMessageListener ready("ready");
    scoped_refptr<const extensions::Extension> extension =
        extensions::ChromeTestExtensionLoader(profile).LoadExtension(
            dir_.UnpackedPath());
    ASSERT_TRUE(extension);
    ASSERT_TRUE(extension_id_.empty() || extension_id_ == extension->id());
    extension_id_ = extension->id();
    ASSERT_TRUE(ready.WaitUntilSatisfied());
  }

  // Runs `script` in the extension's background in `profile`; the script
  // ends with chrome.test.sendScriptResult().
  base::Value Run(Profile* profile, const std::string& script) {
    return extensions::BackgroundScriptExecutor::ExecuteScript(
        profile, extension_id_, script,
        extensions::BackgroundScriptExecutor::ResultCapture::kSendScriptResult);
  }

  // What the promise `call` gives, through `then` (a function of its
  // result), or "error: <message>" when it fails.
  std::string Call(Profile* profile,
                   const std::string& call,
                   const std::string& then = "(r) => JSON.stringify(r)") {
    base::Value result = Run(
        profile,
        base::StrCat({"(", call, ").then(", then,
                      ").then((r) => chrome.test.sendScriptResult(String(r)),"
                      " (e) => chrome.test.sendScriptResult('error: ' + "
                      "e.message));"}));
    return result.is_string() ? result.GetString() : "no result";
  }

  // The URLs of the tabs a promise of tabs gives, one per line.
  std::string TabUrls(Profile* profile, const std::string& call) {
    return Call(profile, call,
                "(tabs) => tabs.map((t) => t.url || t.pendingUrl).join('\\n')");
  }

  // Whether the listener's list (self.created, ...) has `value`: a number
  // (a tab or group id, matched exactly) or a quoted string (a part of a
  // URL).
  bool Heard(Profile* profile,
             const std::string& list,
             const std::string& value) {
    return Run(profile,
               base::StrCat({"((want) => chrome.test.sendScriptResult(self.",
                             list,
                             ".some((v) => typeof want === 'number' ? v === "
                             "want : String(v).includes(want))))(",
                             value, ");"}))
        .GetIfBool()
        .value_or(false);
  }

  // Opens `path` in a new tab of the active Space, as Cmd+T does: a tab of
  // the Space's profile.
  content::WebContents* OpenInActiveSpace(const std::string& path) {
    NavigateParams params(browser(), embedded_test_server()->GetURL(path),
                          ui::PAGE_TRANSITION_TYPED);
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
    ui_test_utils::NavigateToURL(&params);
    return params.navigated_or_inserted_contents;
  }

  std::optional<tab_groups::TabGroupId> SpaceOf(
      content::WebContents* contents) {
    tabs::TabInterface* tab =
        contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
    return tab ? tab->GetGroup() : std::nullopt;
  }

  // The profile folder of the Space `contents` is in, in its window.
  std::optional<std::string> SpaceProfileOf(content::WebContents* contents) {
    tabs::TabInterface* tab =
        contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
    if (!tab || !tab->GetGroup()) {
      return std::nullopt;
    }
    KoanWorkspaceController* spaces =
        GetSpaces(tab->GetBrowserWindowInterface());
    const std::optional<KoanWorkspaceController::SpaceInfo> space =
        spaces ? spaces->GetSpace(*tab->GetGroup()) : std::nullopt;
    return space ? std::optional<std::string>(space->profile) : std::nullopt;
  }

  // A tab of the host in the Default Space and one of Work in Office.
  void OpenTabsInBothSpaces() {
    spaces_->SwitchTo(default_space_);
    host_tab_ = OpenInActiveSpace("/title2.html?host-tab");
    ASSERT_TRUE(host_tab_);
    ASSERT_EQ(host(), ProfileOf(host_tab_));
    spaces_->SwitchTo(office_);
    work_tab_ = OpenInActiveSpace("/title2.html?work-tab");
    ASSERT_TRUE(work_tab_);
    ASSERT_EQ(work(), ProfileOf(work_tab_));
  }

  std::string WindowId() {
    return base::NumberToString(
        extensions::ExtensionTabUtil::GetWindowId(browser()));
  }

  // The tabs `profile`'s extension lists in the Koan window, in order, each
  // by its page's query ("-" for none), after "gaps " when their indexes
  // aren't 0, 1, 2...
  std::string Listed(Profile* profile) {
    return Call(profile, "chrome.tabs.query({windowId: " + WindowId() + "})",
                "(tabs) => (tabs.every((t, i) => t.index === i) ? '' : "
                "'gaps ') + tabs.map((t) => (t.url || t.pendingUrl)"
                ".split('?')[1] || '-').join(',')");
  }

  // A new Space of `profile_dir` (empty: the host's) after the active one,
  // shown.
  tab_groups::TabGroupId NewSpace(const std::u16string& name,
                                  const std::string& profile_dir) {
    const size_t count = spaces_->GetSpaces().size();
    spaces_->CreateSpace(name, u"", {}, std::string(), profile_dir);
    EXPECT_TRUE(WaitForSpaceCount(browser(), count + 1));
    return *spaces_->GetActiveSpace();
  }

  // What tabs.move(`contents`, `properties`) from `profile`'s extension
  // gives: the moved tab's index, or the error.
  std::string Move(Profile* profile,
                   content::WebContents* contents,
                   const std::string& properties) {
    return Call(profile,
                "chrome.tabs.move(" + base::NumberToString(TabIdOf(contents)) +
                    ", " + properties + ")",
                "(t) => String(t.index)");
  }

  raw_ptr<KoanWorkspaceController> spaces_ = nullptr;
  tab_groups::TabGroupId default_space_ = tab_groups::TabGroupId::CreateEmpty();
  tab_groups::TabGroupId office_ = tab_groups::TabGroupId::CreateEmpty();
  // After Work is deleted: its profile is gone.
  void ForgetWork() { work_ = nullptr; }

  std::string work_dir_;
  raw_ptr<content::WebContents> host_tab_ = nullptr;
  raw_ptr<content::WebContents> work_tab_ = nullptr;

 private:
  base::test::ScopedFeatureList features_;
  raw_ptr<Profile> work_ = nullptr;
  extensions::TestExtensionDir dir_;
  std::string extension_id_;
};

}  // namespace

// tabs.query and the windows API list the Koan window as each extension's
// window, with only its own profile's tabs, whichever Space is in front.
IN_PROC_BROWSER_TEST_F(KoanProfileExtensionTabsBrowserTest,
                       ListsOnlyItsProfilesTabs) {
  ASSERT_NO_FATAL_FAILURE(OpenTabsInBothSpaces());
  for (const tab_groups::TabGroupId& front : {default_space_, office_}) {
    spaces_->SwitchTo(front);
    SCOPED_TRACE(front == office_ ? "Office in front" : "Default in front");
    for (const std::string& query : std::vector<std::string>{
             "chrome.tabs.query({})",
             "chrome.tabs.query({currentWindow: true})",
             "chrome.tabs.query({lastFocusedWindow: true})",
             "chrome.tabs.query({windowId: " + WindowId() + "})",
             "chrome.windows.getCurrent({populate: true}).then((w) => w.tabs)",
             "chrome.windows.get(" + WindowId() +
                 ", {populate: true}).then((w) => w.tabs)",
             "chrome.windows.getLastFocused({populate: true})"
             ".then((w) => w.tabs)",
             "chrome.windows.getAll({populate: true})"
             ".then((ws) => ws.flatMap((w) => w.tabs))"}) {
      SCOPED_TRACE(query);
      const std::string from_host = TabUrls(host(), query);
      EXPECT_NE(std::string::npos, from_host.find("host-tab")) << from_host;
      EXPECT_EQ(std::string::npos, from_host.find("work-tab")) << from_host;
      const std::string from_work = TabUrls(work(), query);
      EXPECT_NE(std::string::npos, from_work.find("work-tab")) << from_work;
      EXPECT_EQ(std::string::npos, from_work.find("host-tab")) << from_work;
    }
    // Both see the one Koan window, as theirs.
    EXPECT_EQ("[" + WindowId() + "]",
              Call(host(), "chrome.windows.getAll()",
                   "(ws) => JSON.stringify(ws.map((w) => w.id))"));
    EXPECT_EQ("[" + WindowId() + "]",
              Call(work(), "chrome.windows.getAll()",
                   "(ws) => JSON.stringify(ws.map((w) => w.id))"));
  }
}

// A tab id of the other profile fails as a missing tab does: get, update,
// remove, discard, highlight, move and scripting; the extension's own tab
// works. captureVisibleTab takes only its own profile's active tab.
IN_PROC_BROWSER_TEST_F(KoanProfileExtensionTabsBrowserTest,
                       OtherProfilesTabIdsFail) {
  ASSERT_NO_FATAL_FAILURE(OpenTabsInBothSpaces());
  const std::string host_id = base::NumberToString(TabIdOf(host_tab_));
  const std::string work_id = base::NumberToString(TabIdOf(work_tab_));

  struct Side {
    raw_ptr<Profile> profile;
    std::string own;
    std::string other;
    std::string own_marker;
  };
  for (const Side& side : {Side{host(), host_id, work_id, "host-tab"},
                           Side{work(), work_id, host_id, "work-tab"}}) {
    SCOPED_TRACE(side.profile == work() ? "Work's extension"
                                        : "the host's extension");
    const std::string missing = "error: No tab with id: " + side.other + ".";
    EXPECT_EQ(missing,
              Call(side.profile, "chrome.tabs.get(" + side.other + ")"));
    EXPECT_EQ(missing, Call(side.profile, "chrome.tabs.update(" + side.other +
                                              ", {url: 'about:blank'})"));
    EXPECT_EQ(missing,
              Call(side.profile, "chrome.tabs.remove(" + side.other + ")"));
    EXPECT_EQ(missing,
              Call(side.profile, "chrome.tabs.discard(" + side.other + ")"));
    EXPECT_EQ(missing, Call(side.profile, "chrome.tabs.move(" + side.other +
                                              ", {index: -1})"));
    EXPECT_EQ(missing,
              Call(side.profile, "chrome.tabs.reload(" + side.other + ")"));
    EXPECT_NE(
        std::string::npos,
        Call(side.profile, "chrome.scripting.executeScript({target: {tabId: " +
                               side.other + "}, func: () => document.title})")
            .find("error: No tab with id"));
    // The other profile's tab by its index in the window.
    const int other_index = tabs()->GetIndexOfWebContents(
        side.profile == work() ? host_tab_.get() : work_tab_.get());
    EXPECT_EQ(
        "error: No tab at index: " + base::NumberToString(other_index) + ".",
        Call(side.profile,
             "chrome.tabs.highlight({windowId: " + WindowId() + ", tabs: [" +
                 base::NumberToString(other_index) + "]})",
             "(w) => 'highlighted'"));

    // Its own tab works.
    EXPECT_NE(
        std::string::npos,
        Call(side.profile, "chrome.tabs.get(" + side.own + ")", "(t) => t.url")
            .find(side.own_marker));
    EXPECT_EQ("[\"Title Of Awesomeness\"]",
              Call(side.profile,
                   "chrome.scripting.executeScript({target: {tabId: " +
                       side.own + "}, func: () => document.title})",
                   "(r) => JSON.stringify(r.map((x) => x.result))"));
  }
  // Both tabs are still there.
  EXPECT_NE(TabStripModel::kNoTab, tabs()->GetIndexOfWebContents(host_tab_));
  EXPECT_NE(TabStripModel::kNoTab, tabs()->GetIndexOfWebContents(work_tab_));

  // The active tab: Work's extension may update and capture it while Work's
  // tab is in front, not while the host's is.
  spaces_->SwitchTo(default_space_);
  tabs()->ActivateTabAt(tabs()->GetIndexOfWebContents(host_tab_));
  EXPECT_EQ("error: No selected tab",
            Call(work(), "chrome.tabs.update({muted: true})"));
  EXPECT_EQ("error: " + std::string(kOtherProfileTabError),
            Call(work(), "chrome.tabs.captureVisibleTab()"));
  spaces_->SwitchTo(office_);
  tabs()->ActivateTabAt(tabs()->GetIndexOfWebContents(work_tab_));
  EXPECT_NE(std::string::npos,
            Call(work(), "chrome.tabs.update({muted: true})", "(t) => t.url")
                .find("work-tab"));
  EXPECT_EQ("error: No selected tab",
            Call(host(), "chrome.tabs.update({muted: true})"));
  EXPECT_EQ("error: " + std::string(kOtherProfileTabError),
            Call(host(), "chrome.tabs.captureVisibleTab()"));
}

// Tab and webNavigation events reach only the extension of the tab's
// profile: onCreated, onUpdated, onActivated, onRemoved, onCommitted.
IN_PROC_BROWSER_TEST_F(KoanProfileExtensionTabsBrowserTest,
                       EventsReachOnlyItsProfile) {
  ASSERT_NO_FATAL_FAILURE(OpenTabsInBothSpaces());
  const std::string host_id = base::NumberToString(TabIdOf(host_tab_));
  const std::string work_id = base::NumberToString(TabIdOf(work_tab_));

  for (const auto& [own, other, id, marker] :
       {std::tuple(host(), work(), host_id, std::string("'host-tab'")),
        std::tuple(work(), host(), work_id, std::string("'work-tab'"))}) {
    SCOPED_TRACE(own == work() ? "a tab of Work" : "a tab of the host");
    EXPECT_TRUE(
        base::test::RunUntil([&] { return Heard(own, "created", id); }));
    EXPECT_TRUE(
        base::test::RunUntil([&] { return Heard(own, "updated", id); }));
    EXPECT_TRUE(
        base::test::RunUntil([&] { return Heard(own, "committed", marker); }));
    EXPECT_FALSE(Heard(other, "created", id));
    EXPECT_FALSE(Heard(other, "updated", id));
    EXPECT_FALSE(Heard(other, "committed", marker));
  }

  // Activating each tab.
  spaces_->SwitchTo(default_space_);
  tabs()->ActivateTabAt(tabs()->GetIndexOfWebContents(host_tab_));
  spaces_->SwitchTo(office_);
  tabs()->ActivateTabAt(tabs()->GetIndexOfWebContents(work_tab_));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return Heard(host(), "activated", host_id); }));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return Heard(work(), "activated", work_id); }));
  EXPECT_FALSE(Heard(host(), "activated", work_id));
  EXPECT_FALSE(Heard(work(), "activated", host_id));

  // Closing each tab.
  tabs()->CloseWebContentsAt(tabs()->GetIndexOfWebContents(work_tab_),
                             TabCloseTypes::CLOSE_USER_GESTURE);
  tabs()->CloseWebContentsAt(tabs()->GetIndexOfWebContents(host_tab_),
                             TabCloseTypes::CLOSE_USER_GESTURE);
  work_tab_ = nullptr;
  host_tab_ = nullptr;
  EXPECT_TRUE(
      base::test::RunUntil([&] { return Heard(host(), "removed", host_id); }));
  EXPECT_TRUE(
      base::test::RunUntil([&] { return Heard(work(), "removed", work_id); }));
  EXPECT_FALSE(Heard(host(), "removed", work_id));
  EXPECT_FALSE(Heard(work(), "removed", host_id));
}

// chrome.tabs.create() from Work's background page (no window of Work's
// own): Work's tab, in Office, whichever Space is in front; from a profile
// with no Space yet, a new Space of it. windows.create() from Work: a new
// Koan window whose tab is Work's, in a Space of Work. Work's extension can't
// close a Koan window.
IN_PROC_BROWSER_TEST_F(KoanProfileExtensionTabsBrowserTest,
                       CreateLandsInItsProfilesSpace) {
  const auto create_tab =
      [&](Profile* profile, const std::string& path) -> content::WebContents* {
    ui_test_utils::TabAddedWaiter added(browser());
    const std::string result =
        Call(profile,
             "chrome.tabs.create({url: '" +
                 embedded_test_server()->GetURL(path).spec() + "'})",
             "(t) => t.id");
    content::WebContents* contents = added.Wait();
    EXPECT_EQ(base::NumberToString(TabIdOf(contents)), result);
    return contents;
  };

  // Office in front: Work's tab, in Office.
  spaces_->SwitchTo(office_);
  content::WebContents* in_office = create_tab(work(), "/title1.html?a");
  EXPECT_EQ(work(), ProfileOf(in_office));
  EXPECT_EQ(office_, SpaceOf(in_office));

  // The Default Space and the host's tab in front: still Work's, in Office.
  spaces_->SwitchTo(default_space_);
  ASSERT_TRUE(OpenInActiveSpace("/title1.html?host-front"));
  content::WebContents* from_default = create_tab(work(), "/title1.html?b");
  EXPECT_EQ(work(), ProfileOf(from_default));
  EXPECT_EQ(office_, SpaceOf(from_default));
  // The host's extension's tab is the host's, in the Default Space.
  spaces_->SwitchTo(default_space_);
  content::WebContents* host_created = create_tab(host(), "/title1.html?c");
  EXPECT_EQ(host(), ProfileOf(host_created));
  EXPECT_EQ(default_space_, SpaceOf(host_created));

  // An Essential (pinned) from Work: Work's too.
  {
    ui_test_utils::TabAddedWaiter added(browser());
    const std::string result =
        Call(work(),
             "chrome.tabs.create({pinned: true, url: '" +
                 embedded_test_server()->GetURL("/title1.html?pinned").spec() +
                 "'})",
             "(t) => t.id");
    content::WebContents* pinned = added.Wait();
    EXPECT_EQ(base::NumberToString(TabIdOf(pinned)), result);
    EXPECT_EQ(work(), ProfileOf(pinned));
    EXPECT_TRUE(tabs::TabInterface::GetFromContents(pinned)->IsPinned());
  }

  // A profile with no Space: its tab makes one, named after it.
  const std::string lab_dir = NewProfile(u"Lab");
  ASSERT_FALSE(lab_dir.empty());
  Profile* lab = real_profiles::GetLoadedProfile(lab_dir);
  ASSERT_NO_FATAL_FAILURE(LoadExtensionInto(lab));
  content::WebContents* in_lab = create_tab(lab, "/title1.html?lab");
  EXPECT_EQ(lab, ProfileOf(in_lab));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return SpaceProfileOf(in_lab) == std::optional(lab_dir); }));
  EXPECT_EQ(3u, spaces_->GetSpaces().size());
  // Lab's extension sees it, Work's doesn't.
  EXPECT_NE(std::string::npos,
            TabUrls(lab, "chrome.tabs.query({})").find("?lab"));
  EXPECT_EQ(std::string::npos,
            TabUrls(work(), "chrome.tabs.query({})").find("?lab"));

  // windows.create() from Work: a Koan window, with Work's tab.
  const size_t windows = Windows().size();
  const std::string window_tabs = Call(
      work(),
      "chrome.windows.create({url: '" +
          embedded_test_server()->GetURL("/title2.html?new-window").spec() +
          "'})",
      "(w) => w.id + ' ' + w.tabs.map((t) => t.url || t.pendingUrl)"
      ".join(',')");
  ASSERT_TRUE(
      base::test::RunUntil([&] { return Windows().size() == windows + 1; }));
  ASSERT_EQ(1u, Windows(browser()).size());
  BrowserWindowInterface* new_window = Windows(browser())[0];
  EXPECT_EQ(host(), new_window->GetProfile());
  const std::string new_window_id = base::NumberToString(
      extensions::ExtensionTabUtil::GetWindowId(new_window));
  EXPECT_EQ(0u, window_tabs.find(new_window_id + " ")) << window_tabs;
  EXPECT_NE(std::string::npos, window_tabs.find("new-window")) << window_tabs;
  content::WebContents* window_tab = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    TabStripModel* model = new_window->GetTabStripModel();
    for (int i = 0; i < model->count(); ++i) {
      if (model->GetWebContentsAt(i)->GetVisibleURL().query() == "new-window") {
        window_tab = model->GetWebContentsAt(i);
      }
    }
    return window_tab != nullptr;
  }));
  EXPECT_EQ(work(), ProfileOf(window_tab));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return SpaceProfileOf(window_tab) == std::optional(work_dir_); }));

  // Work's extension sees both Koan windows, and can't close one.
  EXPECT_EQ("2", Call(work(), "chrome.windows.getAll()",
                      "(ws) => String(ws.length)"));
  EXPECT_EQ("error: " + std::string(kSharedWindowError),
            Call(work(), "chrome.windows.remove(" + new_window_id + ")"));
  EXPECT_EQ(windows + 1, Windows().size());
}

// chrome.action.openPopup() from Work's background finds the Koan window
// (#753 left it "no active window"), by default and by its id.
IN_PROC_BROWSER_TEST_F(KoanProfileExtensionTabsBrowserTest,
                       OpenPopupFindsTheKoanWindow) {
  ASSERT_NO_FATAL_FAILURE(OpenTabsInBothSpaces());
  browser()->GetWindow()->Activate();
  base::RunLoop().RunUntilIdle();
  const bool active = browser()->GetWindow()->IsActive();
  for (const std::string& call :
       {std::string("chrome.action.openPopup()"),
        "chrome.action.openPopup({windowId: " + WindowId() + "})"}) {
    SCOPED_TRACE(call);
    const std::string result = Call(work(), call, "() => 'opened'");
    EXPECT_NE("error: Could not find an active browser window.", result);
    EXPECT_EQ(std::string::npos, result.find("No window with id")) << result;
    // (The first popup may take the focus from the window for the second.)
    if (active && call == "chrome.action.openPopup()") {
      EXPECT_EQ("opened", result);
    }
  }
}

// A tab's index is its place among the tabs its profile's extension sees:
// no gaps for the other profile's tabs (nor Zen's hidden empty tabs), in
// tabs.query, tabs.get and the windows API; an index the extension passes
// (tabs.query({index}), tabs.highlight) is read the same way.
IN_PROC_BROWSER_TEST_F(KoanProfileExtensionTabsBrowserTest,
                       IndexesAreAmongItsProfilesTabs) {
  spaces_->SwitchTo(default_space_);
  content::WebContents* h1 = OpenInActiveSpace("/title2.html?h1");
  spaces_->SwitchTo(office_);
  content::WebContents* w1 = OpenInActiveSpace("/title2.html?w1");
  content::WebContents* w2 = OpenInActiveSpace("/title2.html?w2");
  NewSpace(u"Home", std::string());
  content::WebContents* h2 = OpenInActiveSpace("/title2.html?h2");
  NewSpace(u"Studio", work_dir_);
  content::WebContents* w3 = OpenInActiveSpace("/title2.html?w3");
  ASSERT_TRUE(h1 && w1 && w2 && h2 && w3);
  // In the window: h1 (Default), w1 w2 (Office), h2 (Home), w3 (Studio).
  ASSERT_LT(tabs()->GetIndexOfWebContents(h1),
            tabs()->GetIndexOfWebContents(w1));
  ASSERT_LT(tabs()->GetIndexOfWebContents(h2),
            tabs()->GetIndexOfWebContents(w3));

  EXPECT_EQ("w1,w2,w3", Listed(work()));
  const std::string from_host = Listed(host());
  EXPECT_FALSE(from_host.starts_with("gaps")) << from_host;
  EXPECT_LT(from_host.find("h1"), from_host.find("h2")) << from_host;
  const std::string host_h2 =
      Call(host(), "chrome.tabs.get(" + base::NumberToString(TabIdOf(h2)) + ")",
           "(t) => String(t.index)");

  // tabs.get, windows.get({populate}).
  EXPECT_EQ(
      "2",
      Call(work(), "chrome.tabs.get(" + base::NumberToString(TabIdOf(w3)) + ")",
           "(t) => String(t.index)"));
  EXPECT_EQ(
      "0,1,2",
      Call(work(), "chrome.windows.get(" + WindowId() + ", {populate: true})",
           "(w) => w.tabs.map((t) => t.index).join(',')"));

  // tabs.query({index}).
  EXPECT_EQ("w2", Call(work(), "chrome.tabs.query({index: 1})",
                       "(tabs) => tabs.map((t) => (t.url || t.pendingUrl)"
                       ".split('?')[1]).join(',')"));
  EXPECT_EQ("", Call(work(), "chrome.tabs.query({index: 3})",
                     "(tabs) => tabs.map((t) => t.url).join(',')"));
  EXPECT_EQ("h2", Call(host(), "chrome.tabs.query({index: " + host_h2 + "})",
                       "(tabs) => tabs.map((t) => (t.url || t.pendingUrl)"
                       ".split('?')[1]).join(',')"));

  // tabs.highlight: Work's index 1 is w2, 3 is none.
  EXPECT_EQ(
      "highlighted",
      Call(work(),
           "chrome.tabs.highlight({windowId: " + WindowId() + ", tabs: [1]})",
           "() => 'highlighted'"));
  EXPECT_EQ(w2, tabs()->GetActiveWebContents());
  EXPECT_EQ(
      "error: No tab at index: 3.",
      Call(work(),
           "chrome.tabs.highlight({windowId: " + WindowId() + ", tabs: [3]})",
           "() => 'highlighted'"));
  EXPECT_EQ(w2, tabs()->GetActiveWebContents());
}

// tabs.move by index never takes a tab into another profile's Space (#789
// would then reopen it there, as a new tab): it goes right before the tab of
// its profile at that index, into that tab's Space, or after its last one.
// onMoved gives the indexes among the profile's tabs. Across windows, into
// a Space of its profile there, or refused when there is none.
IN_PROC_BROWSER_TEST_F(KoanProfileExtensionTabsBrowserTest,
                       MoveByIndexStaysInItsProfile) {
  spaces_->SwitchTo(default_space_);
  content::WebContents* h1 = OpenInActiveSpace("/title2.html?h1");
  spaces_->SwitchTo(office_);
  content::WebContents* w1 = OpenInActiveSpace("/title2.html?w1");
  content::WebContents* w2 = OpenInActiveSpace("/title2.html?w2");
  const tab_groups::TabGroupId home = NewSpace(u"Home", std::string());
  content::WebContents* h2 = OpenInActiveSpace("/title2.html?h2");
  const tab_groups::TabGroupId studio = NewSpace(u"Studio", work_dir_);
  content::WebContents* w3 = OpenInActiveSpace("/title2.html?w3");
  ASSERT_TRUE(h1 && w1 && w2 && h2 && w3);
  const int w1_id = TabIdOf(w1);
  ASSERT_EQ("w1,w2,w3", Listed(work()));

  // After Work's last tab: into Studio, past the host's Home.
  EXPECT_EQ("2", Move(work(), w1, "{index: 2}"));
  EXPECT_EQ(studio, SpaceOf(w1));
  EXPECT_EQ("w2,w3,w1", Listed(work()));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return Heard(work(), "moved", "'" + base::NumberToString(w1_id) + ":0>2'");
  }));
  // Before Work's first tab: into Office.
  EXPECT_EQ("0", Move(work(), w1, "{index: 0}"));
  EXPECT_EQ(office_, SpaceOf(w1));
  EXPECT_EQ("w1,w2,w3", Listed(work()));
  // Before w2, from Studio: into Office.
  EXPECT_EQ("1", Move(work(), w3, "{index: 1}"));
  EXPECT_EQ(office_, SpaceOf(w3));
  EXPECT_EQ("w1,w3,w2", Listed(work()));
  // Past the end: after Work's last tab.
  EXPECT_EQ("2", Move(work(), w1, "{index: 50}"));
  EXPECT_EQ(office_, SpaceOf(w1));
  EXPECT_EQ("w3,w2,w1", Listed(work()));

  // The host's tab to its last place: into Home, never into Office.
  Move(host(), h1, "{index: -1}");
  EXPECT_EQ(home, SpaceOf(h1));

  // None of them was reopened in another profile: the same tabs, ids and
  // profiles, and no move was heard by the other profile's extension.
  base::RunLoop().RunUntilIdle();
  for (content::WebContents* contents : {w1, w2, w3}) {
    EXPECT_NE(TabStripModel::kNoTab, tabs()->GetIndexOfWebContents(contents));
    EXPECT_EQ(work(), ProfileOf(contents));
    EXPECT_EQ(work_dir_, SpaceProfileOf(contents));
    // (Only the host's own ids: none of Work's tabs, by id.)
    EXPECT_FALSE(Run(host(),
                     "chrome.test.sendScriptResult(self.moved.some((m) => "
                     "m.startsWith('" +
                         base::NumberToString(TabIdOf(contents)) + ":')));")
                     .GetIfBool()
                     .value_or(true));
  }
  for (content::WebContents* contents : {h1, h2}) {
    EXPECT_EQ(host(), ProfileOf(contents));
    EXPECT_EQ(std::string(), SpaceProfileOf(contents));
  }
  EXPECT_EQ(w1_id, TabIdOf(w1));

  // To another Koan window (Work's windows.create() makes one with a Space
  // of Work): before Work's first tab there, in its Space.
  const std::string new_window_id =
      Call(work(),
           "chrome.windows.create({url: '" +
               embedded_test_server()->GetURL("/title2.html?w4").spec() + "'})",
           "(w) => String(w.id)");
  ASSERT_TRUE(base::test::RunUntil([&] { return Windows().size() == 2u; }));
  BrowserWindowInterface* other = Windows(browser())[0];
  TabStripModel* other_tabs = other->GetTabStripModel();
  ASSERT_TRUE(base::test::RunUntil([&] {
    for (int i = 0; i < other_tabs->count(); ++i) {
      if (other_tabs->GetWebContentsAt(i)->GetVisibleURL().query() == "w4" &&
          SpaceProfileOf(other_tabs->GetWebContentsAt(i)) == work_dir_) {
        return true;
      }
    }
    return false;
  }));
  EXPECT_EQ("0",
            Move(work(), w2, "{windowId: " + new_window_id + ", index: 0}"));
  EXPECT_EQ(other_tabs, tabs::TabInterface::GetFromContents(w2)
                            ->GetBrowserWindowInterface()
                            ->GetTabStripModel());
  EXPECT_EQ(work(), ProfileOf(w2));
  EXPECT_EQ(work_dir_, SpaceProfileOf(w2));
  // The host's tab: into a Space of the host there, or refused.
  KoanWorkspaceController* other_spaces = GetSpaces(other);
  ASSERT_TRUE(other_spaces);
  const bool has_host_space =
      std::ranges::any_of(other_spaces->GetSpaces(),
                          [](const KoanWorkspaceController::SpaceInfo& space) {
                            return space.profile.empty();
                          });
  const std::string moved_h2 =
      Move(host(), h2, "{windowId: " + new_window_id + ", index: 0}");
  if (has_host_space) {
    EXPECT_EQ(std::string(), SpaceProfileOf(h2)) << moved_h2;
  } else {
    EXPECT_EQ("error: " + std::string(kNoProfileSpaceError), moved_h2);
    EXPECT_EQ(home, SpaceOf(h2));
  }
  EXPECT_EQ(host(), ProfileOf(h2));
}

// A new Space's tabGroups.onCreated reaches the extension of the Space's
// profile only: upstream reports the group before Koan has written its
// profile (#796).
IN_PROC_BROWSER_TEST_F(KoanProfileExtensionTabsBrowserTest,
                       NewSpaceOnCreatedReachesItsProfile) {
  const tab_groups::TabGroupId studio = NewSpace(u"Studio", work_dir_);
  const std::string studio_id =
      base::NumberToString(extensions::ExtensionTabUtil::GetGroupId(studio));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return Heard(work(), "groupsCreated", studio_id); }));
  const tab_groups::TabGroupId home = NewSpace(u"Home", std::string());
  const std::string home_id =
      base::NumberToString(extensions::ExtensionTabUtil::GetGroupId(home));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return Heard(host(), "groupsCreated", home_id); }));
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(Heard(host(), "groupsCreated", studio_id));
  EXPECT_FALSE(Heard(work(), "groupsCreated", home_id));
  // Each sees its Space by id.
  EXPECT_EQ(studio_id, Call(work(), "chrome.tabGroups.get(" + studio_id + ")",
                            "(g) => String(g.id)"));
  EXPECT_EQ(home_id, Call(host(), "chrome.tabGroups.get(" + home_id + ")",
                          "(g) => String(g.id)"));
}

// chrome.sessions: the host's Recently Closed holds every profile's closed
// tabs (#752 records each one's profile); each extension lists and restores
// only its own profile's (#796: Work's reads the host's list), restore()
// with no id gives its profile's most recent, back in its profile, and a
// closed tab of the other profile can't be restored by its id.
IN_PROC_BROWSER_TEST_F(KoanProfileExtensionTabsBrowserTest,
                       RecentlyClosedListsOnlyItsProfilesTabs) {
  ASSERT_NO_FATAL_FAILURE(OpenTabsInBothSpaces());
  for (content::WebContents* contents : {work_tab_.get(), host_tab_.get()}) {
    tabs()->CloseWebContentsAt(tabs()->GetIndexOfWebContents(contents),
                               TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  }
  work_tab_ = nullptr;
  host_tab_ = nullptr;
  const std::string closed =
      "chrome.sessions.getRecentlyClosed({}).then((items) => items.flatMap("
      "(i) => i.tab ? [i.tab] : (i.window ? i.window.tabs : [])))";
  std::string from_host;
  EXPECT_TRUE(base::test::RunUntil([&] {
    from_host = TabUrls(host(), closed);
    return from_host.find("host-tab") != std::string::npos;
  })) << from_host;
  EXPECT_EQ(std::string::npos, from_host.find("work-tab")) << from_host;
  const std::string from_work = TabUrls(work(), closed);
  EXPECT_NE(std::string::npos, from_work.find("work-tab")) << from_work;
  EXPECT_EQ(std::string::npos, from_work.find("host-tab")) << from_work;

  // The host's closed tab, by its id, from Work's extension: refused.
  const std::string host_closed_id = Call(
      host(), "chrome.sessions.getRecentlyClosed({})",
      "(items) => items.find((i) => i.tab && i.tab.url.includes('host-tab'))"
      ".tab.sessionId");
  EXPECT_EQ(0u,
            Call(work(), "chrome.sessions.restore('" + host_closed_id + "')")
                .find("error: "));

  // restore() from Work: Work's tab (the host's is the most recent), Work's,
  // in a Space of Work.
  for (const auto& [profile, marker] :
       {std::pair(work(), std::string("work-tab")),
        std::pair(host(), std::string("host-tab"))}) {
    SCOPED_TRACE(marker);
    ui_test_utils::TabAddedWaiter added(browser());
    const std::string restored = Call(profile, "chrome.sessions.restore()",
                                      "(s) => s.tab.url || s.tab.pendingUrl");
    EXPECT_NE(std::string::npos, restored.find(marker)) << restored;
    content::WebContents* contents = added.Wait();
    ASSERT_TRUE(contents);
    EXPECT_EQ(profile, ProfileOf(contents));
    EXPECT_TRUE(base::test::RunUntil([&] {
      return SpaceProfileOf(contents) ==
             (profile == work() ? work_dir_ : std::string());
    }));
  }
}

// A deleted profile's closed tabs (#759): Delete takes them out of the
// host's Recently Closed (#781), so no extension's chrome.sessions lists or
// restores them any more, while the host's own closed tab stays listed and
// restorable.
IN_PROC_BROWSER_TEST_F(KoanProfileExtensionTabsBrowserTest,
                       RecentlyClosedOfADeletedProfileIsGone) {
  sessions::TabRestoreService* closed =
      TabRestoreServiceFactory::GetForProfile(host());
  TabRestoreServiceLoadWaiter waiter(closed);
  closed->LoadTabsFromLastSession();
  waiter.Wait();
  ASSERT_NO_FATAL_FAILURE(OpenTabsInBothSpaces());
  for (content::WebContents* contents : {work_tab_.get(), host_tab_.get()}) {
    tabs()->CloseWebContentsAt(tabs()->GetIndexOfWebContents(contents),
                               TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  }
  work_tab_ = nullptr;
  host_tab_ = nullptr;
  // The closed tab of Work's session id, from the host's list.
  const auto work_closed_id = [&]() -> std::optional<int> {
    for (const auto& entry : closed->entries()) {
      if (entry->type != sessions::tab_restore::Type::TAB) {
        continue;
      }
      for (const sessions::SerializedNavigationEntry& navigation :
           static_cast<const sessions::tab_restore::Tab&>(*entry)
               .navigations) {
        if (navigation.virtual_url().query() == "work-tab") {
          return entry->id.id();
        }
      }
    }
    return std::nullopt;
  };
  std::optional<int> id;
  ASSERT_TRUE(base::test::RunUntil([&] {
    id = work_closed_id();
    return id.has_value();
  }));
  const std::string closed_tabs =
      "chrome.sessions.getRecentlyClosed({}).then((items) => items.flatMap("
      "(i) => i.tab ? [i.tab] : (i.window ? i.window.tabs : [])))";
  ASSERT_NE(std::string::npos, TabUrls(work(), closed_tabs).find("work-tab"));

  // Arc's rule: Office moves to Default first. Then Work is deleted.
  spaces_->SetSpaceProfile(office_, std::string());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return spaces_->GetSpaceProfile(office_).empty(); }));
  base::test::TestFuture<void> deleted;
  ASSERT_TRUE(DeleteSpaceProfile(host(), work_dir_, deleted.GetCallback()));
  ForgetWork();
  ASSERT_TRUE(deleted.Wait());
  EXPECT_FALSE(work_closed_id());

  // The host's extension: its own closed tab, and nothing of Work's, by the
  // list or by Work's old id.
  const std::string from_host = TabUrls(host(), closed_tabs);
  EXPECT_NE(std::string::npos, from_host.find("host-tab")) << from_host;
  EXPECT_EQ(std::string::npos, from_host.find("work-tab")) << from_host;
  EXPECT_EQ(0u, Call(host(), "chrome.sessions.restore('" +
                                 base::NumberToString(*id) + "')")
                    .find("error: "));
  ui_test_utils::TabAddedWaiter added(browser());
  const std::string restored = Call(host(), "chrome.sessions.restore()",
                                    "(s) => s.tab.url || s.tab.pendingUrl");
  EXPECT_NE(std::string::npos, restored.find("host-tab")) << restored;
  content::WebContents* contents = added.Wait();
  ASSERT_TRUE(contents);
  EXPECT_EQ(host(), ProfileOf(contents));
}

// tabGroups: each extension sees the Spaces of its own profile only.
IN_PROC_BROWSER_TEST_F(KoanProfileExtensionTabsBrowserTest,
                       TabGroupsAreItsProfilesSpaces) {
  ASSERT_NO_FATAL_FAILURE(OpenTabsInBothSpaces());
  const std::string default_id = base::NumberToString(
      extensions::ExtensionTabUtil::GetGroupId(default_space_));
  const std::string office_id =
      base::NumberToString(extensions::ExtensionTabUtil::GetGroupId(office_));
  const std::string ids = "(gs) => JSON.stringify(gs.map((g) => g.id))";
  EXPECT_EQ("[" + default_id + "]",
            Call(host(), "chrome.tabGroups.query({})", ids));
  EXPECT_EQ("[" + office_id + "]",
            Call(work(), "chrome.tabGroups.query({})", ids));
  EXPECT_EQ("error: No group with id: " + office_id + ".",
            Call(host(), "chrome.tabGroups.get(" + office_id + ")"));
  EXPECT_EQ("error: No group with id: " + default_id + ".",
            Call(work(), "chrome.tabGroups.get(" + default_id + ")"));
  EXPECT_EQ(office_id, Call(work(), "chrome.tabGroups.get(" + office_id + ")",
                            "(g) => g.id"));

  // Closing a Space of Work: onRemoved reaches Work's extension only, though
  // the group is empty by then.
  spaces_->CreateSpace(u"Studio", u"", {}, std::string(), work_dir_);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 3));
  const tab_groups::TabGroupId studio = *spaces_->GetActiveSpace();
  ASSERT_TRUE(OpenInActiveSpace("/title1.html?studio"));
  const std::string studio_id =
      base::NumberToString(extensions::ExtensionTabUtil::GetGroupId(studio));
  EXPECT_EQ("[" + office_id + "," + studio_id + "]",
            Call(work(), "chrome.tabGroups.query({})", ids));
  spaces_->DeleteSpaceForSync(studio);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return Heard(work(), "groupsRemoved", studio_id); }));
  EXPECT_FALSE(Heard(host(), "groupsRemoved", studio_id));
}

// With features::kKoanRealProfiles off nothing changes: a tab's index is its
// place in the window, tabs.move and tabs.query({index}) take the window's
// indexes, and a new Space's tabGroups.onCreated reaches the extension.
class KoanProfileExtensionTabsFlagOffBrowserTest : public InProcessBrowserTest {
 public:
  KoanProfileExtensionTabsFlagOffBrowserTest() {
    features_.InitAndDisableFeature(features::kKoanRealProfiles);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
    ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
    dir_.WriteManifest(kManifest);
    dir_.WriteFile(FILE_PATH_LITERAL("background.js"), kBackground);
    dir_.WriteFile(FILE_PATH_LITERAL("popup.html"), "<title>Popup</title>");
    ExtensionTestMessageListener ready("ready");
    scoped_refptr<const extensions::Extension> extension =
        extensions::ChromeTestExtensionLoader(browser()->GetProfile())
            .LoadExtension(dir_.UnpackedPath());
    ASSERT_TRUE(extension);
    extension_id_ = extension->id();
    ASSERT_TRUE(ready.WaitUntilSatisfied());
  }

 protected:
  std::string Call(const std::string& call, const std::string& then) {
    base::Value result = extensions::BackgroundScriptExecutor::ExecuteScript(
        browser()->GetProfile(), extension_id_,
        base::StrCat({"(", call, ").then(", then,
                      ").then((r) => chrome.test.sendScriptResult(String(r)),"
                      " (e) => chrome.test.sendScriptResult('error: ' + "
                      "e.message));"}),
        extensions::BackgroundScriptExecutor::ResultCapture::kSendScriptResult);
    return result.is_string() ? result.GetString() : "no result";
  }

  content::WebContents* Open(const std::string& path) {
    NavigateParams params(browser(), embedded_test_server()->GetURL(path),
                          ui::PAGE_TRANSITION_TYPED);
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
    ui_test_utils::NavigateToURL(&params);
    return params.navigated_or_inserted_contents;
  }

 private:
  base::test::ScopedFeatureList features_;
  extensions::TestExtensionDir dir_;
  std::string extension_id_;
};

IN_PROC_BROWSER_TEST_F(KoanProfileExtensionTabsFlagOffBrowserTest,
                       IndexesAreTheWindows) {
  KoanWorkspaceController* spaces = GetSpaces(browser());
  ASSERT_TRUE(spaces);
  TabStripModel* model = browser()->GetTabStripModel();
  content::WebContents* a = Open("/title2.html?a");
  spaces->CreateSpace(u"Two", u"", {}, std::string(), std::string());
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  const tab_groups::TabGroupId two = *spaces->GetActiveSpace();
  content::WebContents* b = Open("/title2.html?b");
  content::WebContents* c = Open("/title2.html?c");
  ASSERT_TRUE(a && b && c);

  // tabs.get and tabs.query({index}): the window's indexes.
  for (content::WebContents* contents : {a, b, c}) {
    const std::string index =
        base::NumberToString(model->GetIndexOfWebContents(contents));
    EXPECT_EQ(index, Call("chrome.tabs.get(" +
                              base::NumberToString(TabIdOf(contents)) + ")",
                          "(t) => String(t.index)"));
    EXPECT_EQ(
        base::NumberToString(TabIdOf(contents)),
        Call("chrome.tabs.query({windowId: " +
                 base::NumberToString(
                     extensions::ExtensionTabUtil::GetWindowId(browser())) +
                 ", index: " + index + "})",
             "(tabs) => tabs.map((t) => t.id).join(',')"));
  }
  // tabs.move to the window's index of b: c goes there, as upstream.
  const int b_index = model->GetIndexOfWebContents(b);
  EXPECT_EQ(base::NumberToString(b_index),
            Call("chrome.tabs.move(" + base::NumberToString(TabIdOf(c)) +
                     ", {index: " + base::NumberToString(b_index) + "})",
                 "(t) => String(t.index)"));
  EXPECT_EQ(b_index, model->GetIndexOfWebContents(c));

  // To another window, at its end (-1): the window's index there.
  const std::string other_id =
      Call("chrome.windows.create({url: 'about:blank'})", "(w) => w.id");
  BrowserWindowInterface* other = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
        [&](BrowserWindowInterface* window) {
          if (base::NumberToString(extensions::ExtensionTabUtil::GetWindowId(
                  window)) == other_id) {
            other = window;
          }
          return true;
        });
    return other != nullptr;
  }));
  // (Upstream's index, not the one asked for: Koan then puts the tab into
  // the window's Space, which may move it.)
  EXPECT_EQ("1 " + other_id,
            Call("chrome.tabs.move(" + base::NumberToString(TabIdOf(a)) +
                     ", {windowId: " + other_id + ", index: -1})",
                 "(t) => (t.index >= 0 ? 1 : 0) + ' ' + t.windowId"));
  EXPECT_EQ(other->GetTabStripModel(), tabs::TabInterface::GetFromContents(a)
                                           ->GetBrowserWindowInterface()
                                           ->GetTabStripModel());

  // The new Space's onCreated reached the extension.
  const std::string two_id =
      base::NumberToString(extensions::ExtensionTabUtil::GetGroupId(two));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return Call("Promise.resolve(self.groupsCreated)",
                "(ids) => ids.includes(" + two_id + ")") == "true";
  }));
}

}  // namespace koan
