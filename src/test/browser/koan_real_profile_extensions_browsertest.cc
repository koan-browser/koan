// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// A window's extensions follow its active tab's real profile (#753, tracker
// #742, .agent/notes/upstream/real-profiles.md): with
// features::kKoanRealProfiles on, a Space's tabs are of its profile, and the
// toolbar's extensions container, the URL pill's buttons, pins, popups,
// shortcuts, the extensions menu's site access, the post-install UI and
// chrome://extensions are that profile's while one of its tabs is in front.
// Covers the audit's crash rows 4, 5 and 8 (profiles-arc-audit.md): another
// profile's extension clicked or its shortcut pressed on a tab, the menu's
// site access on another profile's tab, chrome.action.openPopup() there.

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/base_switches.h"
#include "base/command_line.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "chrome/browser/extensions/extension_action_runner.h"
#include "chrome/browser/extensions/extension_view_host.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/browser/ui/extensions/extension_action_delegate.h"
#include "chrome/browser/ui/extensions/extension_action_view_model.h"
#include "chrome/browser/ui/extensions/extension_install_ui.h"
#include "chrome/browser/ui/extensions/extensions_container.h"
#include "chrome/browser/ui/extensions/extensions_menu_view_model.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/toolbar/toolbar_action_view_model.h"
#include "chrome/browser/ui/toolbar/toolbar_actions_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "extensions/browser/background_script_executor.h"
#include "extensions/browser/extension_host.h"
#include "extensions/browser/extension_host_test_helper.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/permissions/scripting_permissions_modifier.h"
#include "extensions/browser/permissions_manager.h"
#include "extensions/common/extension.h"
#include "extensions/common/mojom/view_type.mojom.h"
#include "extensions/test/extension_test_message_listener.h"
#include "extensions/test/test_extension_dir.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ublock/koan_ublock_ids.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_compact_mode_controller.h"
#include "koan/browser/ui/views/koan_extensions_hooks.h"
#include "koan/browser/ui/views/koan_profile_extensions.h"
#include "koan/browser/ui/views/koan_sidebar_extensions.h"
#include "koan/browser/ui/views/koan_sidebar_nav_view.h"
#include "koan/browser/ui/views/koan_space_profiles.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/base_window.h"
#include "ui/base/window_open_disposition.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace koan {

namespace {

using ::testing::ElementsAre;

#if BUILDFLAG(IS_MAC)
constexpr int kShortcutModifiers = ui::EF_COMMAND_DOWN | ui::EF_SHIFT_DOWN;
#else
constexpr int kShortcutModifiers = ui::EF_ALT_DOWN | ui::EF_SHIFT_DOWN;
#endif

// The shortcuts of the one-profile extensions, the same in both profiles: a
// command ("ping") and the action's (its popup). "Both" has none.
const ui::Accelerator& PingKey() {
  static const ui::Accelerator key(ui::VKEY_Y, kShortcutModifiers);
  return key;
}
const ui::Accelerator& ActionKey() {
  static const ui::Accelerator key(ui::VKEY_U, kShortcutModifiers);
  return key;
}

// The one-profile extensions' shortcuts (see above).
constexpr char kCommands[] = R"(,
    "commands": {
      "ping": {
        "suggested_key": {"default": "Alt+Shift+Y", "mac": "Command+Shift+Y"},
        "description": "Ping"
      },
      "_execute_action": {
        "suggested_key": {"default": "Alt+Shift+U", "mac": "Command+Shift+U"}
      }
    })";

// An extension with an action and a popup, storage, a background that says
// which command ran, and (`commands`) the shortcuts. `name` tells the
// profiles' extensions apart.
std::string Manifest(std::string_view name, bool commands) {
  return base::StrCat({R"({
    "name": ")",
                       name, R"(",
    "version": "1",
    "manifest_version": 3,
    "action": {"default_popup": "popup.html"},
    "background": {"service_worker": "bg.js"},
    "permissions": ["storage"],
    "host_permissions": ["<all_urls>"])",
                       commands ? kCommands : "", "\n  }"});
}

constexpr char kBackground[] = R"(
  // (No chrome.commands in "Both", which has none.)
  chrome.commands?.onCommand.addListener((command) => {
    chrome.test.sendMessage(command + ':' + chrome.runtime.getManifest().name);
  });
  chrome.test.sendMessage('ready:' + chrome.runtime.getManifest().name);
)";

constexpr char kDefaultOnly[] = "Default only";
constexpr char kWorkOnly[] = "Work only";
constexpr char kBoth[] = "Both";

// A ExtensionsMenuViewModel's action models, as the menu's views make them
// (with no UI of their own).
class FakeActionDelegate : public ExtensionActionDelegate {
 public:
  void AttachToModel(ExtensionActionViewModel* model) override {}
  void DetachFromModel() override {}
  void RegisterCommand() override {}
  void UnregisterCommand() override {}
  bool IsShowingPopup() const override { return false; }
  void HidePopup() override {}
  gfx::NativeView GetPopupNativeViewForTesting() override {
    return gfx::NativeView();
  }
  void TriggerPopup(std::unique_ptr<extensions::ExtensionViewHost> host,
                    PopupShowAction show_action,
                    bool by_user,
                    ShowPopupCallback callback) override {}
  void ShowContextMenuAsFallback() override {}
  void CloseExtensionsMenuIfOpen() override {}
};

class MenuDelegate : public ExtensionsMenuViewModel::Delegate {
 public:
  explicit MenuDelegate(BrowserWindowInterface* window) : window_(window) {}

  std::unique_ptr<ExtensionActionViewModel> CreateActionViewModel(
      const extensions::ExtensionId& extension_id) override {
    return ExtensionActionViewModel::Create(
        extension_id, window_, std::make_unique<FakeActionDelegate>());
  }

 private:
  raw_ptr<BrowserWindowInterface> window_;
};

Profile* ProfileOf(content::WebContents* contents) {
  return contents ? Profile::FromBrowserContext(contents->GetBrowserContext())
                  : nullptr;
}

// How many of the open windows are `profile`'s own (upstream would make one
// for a profile that has none).
int WindowsOf(Profile* profile) {
  int count = 0;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* window) {
        count += window->GetProfile() == profile;
        return true;
      });
  return count;
}

class KoanRealProfileExtensionsBrowserTest : public InProcessBrowserTest {
 public:
  KoanRealProfileExtensionsBrowserTest() {
    features_.InitAndEnableFeature(features::kKoanRealProfiles);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
    ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
    spaces_ = GetSpaces(browser());
    ASSERT_TRUE(spaces_);
    default_space_ = spaces_->GetSpaces()[0].id;
    const std::optional<std::string> dir = CreateSpaceProfile(host(), u"Work");
    ASSERT_TRUE(dir);
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return real_profiles::GetLoadedProfile(*dir) != nullptr; }));
    work_ = real_profiles::GetLoadedProfile(*dir);
    spaces_->CreateSpace(u"Office", u"", {}, std::string(), *dir);
    ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
    office_ = *spaces_->GetActiveSpace();
    spaces_->SwitchTo(default_space_);
    ASSERT_TRUE(WaitForShown(host()));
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
  GURL Page() { return embedded_test_server()->GetURL("/title1.html"); }

  KoanBrowserViewController* controller() {
    return KoanBrowserViewController::From(
        BrowserView::GetBrowserViewForBrowser(browser()));
  }
  KoanProfileExtensions* profile_extensions() {
    return controller()->profile_extensions();
  }
  KoanSidebarExtensionsView* pill() {
    return controller()->compact_mode()->sidebar_nav()->extensions();
  }
  ExtensionsContainer* container() {
    return ExtensionsContainer::From(*browser());
  }

  // Whether the window shows `profile`'s extensions (it follows the active
  // tab in a posted task).
  [[nodiscard]] bool WaitForShown(Profile* profile) {
    return base::test::RunUntil(
        [&] { return profile_extensions()->profile() == profile; });
  }

  // A page in the Office Space (Work), in front.
  content::WebContents* ShowWorkTab() {
    spaces_->SwitchTo(office_);
    NavigateParams params(browser(), Page(), ui::PAGE_TRANSITION_TYPED);
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
    ui_test_utils::NavigateToURL(&params);
    content::WebContents* tab = params.navigated_or_inserted_contents;
    EXPECT_EQ(work(), ProfileOf(tab));
    EXPECT_TRUE(WaitForShown(work()));
    return tab;
  }

  // The Default Space's page, in front.
  content::WebContents* ShowDefaultTab() {
    spaces_->SwitchTo(default_space_);
    content::WebContents* tab = tabs()->GetActiveWebContents();
    EXPECT_EQ(host(), ProfileOf(tab));
    EXPECT_TRUE(WaitForShown(host()));
    return tab;
  }

  // Loads the test extension `name` from `dir` into `profile`, its
  // background running. The same `dir` in two profiles is the same
  // extension (an unpacked extension's ID is its folder's).
  scoped_refptr<const extensions::Extension> Load(
      Profile* profile,
      extensions::TestExtensionDir& dir,
      std::string_view name) {
    dir.WriteManifest(Manifest(name, /*commands=*/name != kBoth));
    dir.WriteFile(FILE_PATH_LITERAL("bg.js"), kBackground);
    dir.WriteFile(FILE_PATH_LITERAL("popup.html"), "<title>popup</title>");
    ExtensionTestMessageListener ready(base::StrCat({"ready:", name}));
    scoped_refptr<const extensions::Extension> extension =
        extensions::ChromeTestExtensionLoader(profile).LoadExtension(
            dir.UnpackedPath());
    EXPECT_TRUE(ready.WaitUntilSatisfied());
    return extension;
  }

  // Default only and Both in Default; Work only and Both in Work.
  void LoadExtensions() {
    default_only_ = Load(host(), default_dir_, kDefaultOnly);
    work_only_ = Load(work(), work_dir_, kWorkOnly);
    both_in_default_ = Load(host(), both_dir_, kBoth);
    both_in_work_ = Load(work(), both_dir_, kBoth);
    ASSERT_TRUE(default_only_ && work_only_ && both_in_default_ &&
                both_in_work_);
    ASSERT_EQ(both_in_default_->id(), both_in_work_->id());
    ASSERT_NE(both_in_default_.get(), both_in_work_.get());
  }

  // Pins exactly `ids`, in that order (whatever pinning by default did).
  void PinOnly(Profile* profile, const std::vector<std::string>& ids) {
    ToolbarActionsModel* model = ToolbarActionsModel::Get(profile);
    ASSERT_TRUE(
        base::test::RunUntil([&] { return model->actions_initialized(); }));
    const std::vector<std::string> pinned = model->pinned_action_ids();
    for (const std::string& id : pinned) {
      model->SetActionVisibility(id, false);
    }
    for (const std::string& id : ids) {
      model->SetActionVisibility(id, true);
    }
    ASSERT_EQ(ids, model->pinned_action_ids());
  }

  base::Value RunInBackground(Profile* profile,
                              const extensions::ExtensionId& id,
                              const std::string& script) {
    return extensions::BackgroundScriptExecutor::ExecuteScript(
        profile, id, script,
        extensions::BackgroundScriptExecutor::ResultCapture::kSendScriptResult);
  }

  // Clicks the extension `id`'s button: its popup's ExtensionHost, in the
  // profile `profile`.
  extensions::ExtensionHost* OpenPopup(Profile* profile,
                                       const extensions::ExtensionId& id) {
    ToolbarActionViewModel* action = container()->GetActionForId(id);
    if (!action) {
      return nullptr;
    }
    extensions::ExtensionHostTestHelper popup(profile, id);
    popup.RestrictToType(extensions::mojom::ViewType::kExtensionPopup);
    action->ExecuteUserAction(
        ToolbarActionViewModel::InvocationSource::kToolbarButton);
    return popup.WaitForHostCompletedFirstLoad();
  }

  bool PressShortcut(const ui::Accelerator& key) {
    return BrowserView::GetBrowserViewForBrowser(browser())
        ->GetFocusManager()
        ->ProcessAccelerator(key);
  }

  raw_ptr<KoanWorkspaceController> spaces_ = nullptr;
  tab_groups::TabGroupId default_space_ = tab_groups::TabGroupId::CreateEmpty();
  tab_groups::TabGroupId office_ = tab_groups::TabGroupId::CreateEmpty();
  scoped_refptr<const extensions::Extension> default_only_;
  scoped_refptr<const extensions::Extension> work_only_;
  scoped_refptr<const extensions::Extension> both_in_default_;
  scoped_refptr<const extensions::Extension> both_in_work_;

 private:
  base::test::ScopedFeatureList features_;
  raw_ptr<Profile> work_ = nullptr;
  extensions::TestExtensionDir default_dir_;
  extensions::TestExtensionDir work_dir_;
  extensions::TestExtensionDir both_dir_;
};

}  // namespace

// The toolbar's container, the pill's buttons and the pins are the active
// tab's profile's: each Space shows its own extensions and keeps its own pins.
IN_PROC_BROWSER_TEST_F(KoanRealProfileExtensionsBrowserTest,
                       ToolbarAndPinsFollowTheActiveTab) {
  LoadExtensions();
  PinOnly(host(), {default_only_->id()});
  PinOnly(work(), {work_only_->id(), both_in_work_->id()});

  ShowDefaultTab();
  EXPECT_EQ(browser(), profile_extensions()->window());
  EXPECT_TRUE(container()->GetActionForId(default_only_->id()));
  EXPECT_TRUE(container()->GetActionForId(both_in_default_->id()));
  EXPECT_FALSE(container()->GetActionForId(work_only_->id()));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return pill()->GetActionIdsForTesting() ==
           std::vector<std::string>{default_only_->id()};
  }));

  ShowWorkTab();
  EXPECT_NE(browser(), profile_extensions()->window());
  EXPECT_EQ(work(), profile_extensions()->window()->GetProfile());
  EXPECT_EQ(browser(), UnwrapProfileWindow(profile_extensions()->window()));
  EXPECT_TRUE(container()->GetActionForId(work_only_->id()));
  EXPECT_TRUE(container()->GetActionForId(both_in_work_->id()));
  EXPECT_FALSE(container()->GetActionForId(default_only_->id()));
  EXPECT_THAT(pill()->GetActionIdsForTesting(),
              ElementsAre(work_only_->id(), both_in_work_->id()));

  // A pin made while Work is in front is Work's.
  ToolbarActionsModel::Get(work())->SetActionVisibility(work_only_->id(),
                                                        false);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return pill()->GetActionIdsForTesting() ==
           std::vector<std::string>{both_in_work_->id()};
  }));
  ShowDefaultTab();
  EXPECT_THAT(pill()->GetActionIdsForTesting(),
              ElementsAre(default_only_->id()));
  EXPECT_THAT(ToolbarActionsModel::Get(host())->pinned_action_ids(),
              ElementsAre(default_only_->id()));
  EXPECT_THAT(ToolbarActionsModel::Get(work())->pinned_action_ids(),
              ElementsAre(both_in_work_->id()));
  // No window of Work's own came up.
  EXPECT_EQ(0, WindowsOf(work()));
}

// A popup is made in its extension's profile and points into this window;
// the extension in both profiles keeps its storage apart.
IN_PROC_BROWSER_TEST_F(KoanRealProfileExtensionsBrowserTest,
                       PopupRunsInTheTabsProfile) {
  LoadExtensions();
  EXPECT_EQ("ok", RunInBackground(host(), both_in_default_->id(),
                                  "chrome.storage.local.set({v: 'default'})"
                                  ".then(() => chrome.test.sendScriptResult("
                                  "'ok'));"));
  EXPECT_EQ("ok", RunInBackground(work(), both_in_work_->id(),
                                  "chrome.storage.local.set({v: 'work'})"
                                  ".then(() => chrome.test.sendScriptResult("
                                  "'ok'));"));
  const char kRead[] = "chrome.storage.local.get('v').then((r) => r.v)";

  ShowWorkTab();
  extensions::ExtensionHost* popup = OpenPopup(work(), both_in_work_->id());
  ASSERT_TRUE(popup);
  EXPECT_EQ(work(), popup->browser_context());
  EXPECT_EQ("work", content::EvalJs(popup->host_contents(), kRead));
  ToolbarActionViewModel* action =
      container()->GetActionForId(both_in_work_->id());
  ASSERT_TRUE(action && action->IsShowingPopup());
  // In this window: the bubble points at a widget of it (the window's, or
  // one of its child widgets, e.g. the sidebar's in compact mode). (The
  // native view is the popup's page's; its top-level widget is the bubble.)
  views::Widget* popup_widget = views::Widget::GetTopLevelWidgetForNativeView(
      action->GetPopupNativeViewForTesting());
  ASSERT_TRUE(popup_widget);
  const views::Widget* window_widget =
      BrowserView::GetBrowserViewForBrowser(browser())->GetWidget();
  const views::BubbleDialogDelegate* bubble =
      popup_widget->widget_delegate()
          ? popup_widget->widget_delegate()->AsBubbleDialogDelegate()
          : nullptr;
  const views::Widget* in = bubble ? bubble->anchor_widget() : popup_widget;
  while (in && in != window_widget) {
    in = in->parent();
  }
  EXPECT_EQ(window_widget, in);
  action->HidePopup();

  ShowDefaultTab();
  popup = OpenPopup(host(), both_in_default_->id());
  ASSERT_TRUE(popup);
  EXPECT_EQ(host(), popup->browser_context());
  EXPECT_EQ("default", content::EvalJs(popup->host_contents(), kRead));
  container()->GetActionForId(both_in_default_->id())->HidePopup();
  EXPECT_EQ(0, WindowsOf(work()));
}

// A shortcut runs the command of the active tab's profile's extension only,
// though both profiles' extensions have it.
IN_PROC_BROWSER_TEST_F(KoanRealProfileExtensionsBrowserTest,
                       ShortcutRunsTheActiveProfilesCommand) {
  LoadExtensions();
  const std::string default_ping = base::StrCat({"ping:", kDefaultOnly});
  const std::string work_ping = base::StrCat({"ping:", kWorkOnly});

  ShowWorkTab();
  {
    ExtensionTestMessageListener in_default(default_ping);
    ExtensionTestMessageListener in_work(work_ping);
    EXPECT_TRUE(PressShortcut(PingKey()));
    EXPECT_TRUE(in_work.WaitUntilSatisfied());
    // Default's would have come first (its registry is the window's): after
    // a round trip through its background, it still hasn't.
    EXPECT_EQ("ok", RunInBackground(host(), default_only_->id(),
                                    "chrome.test.sendScriptResult('ok');"));
    EXPECT_FALSE(in_default.was_satisfied());
  }

  ShowDefaultTab();
  {
    ExtensionTestMessageListener in_default(default_ping);
    ExtensionTestMessageListener in_work(work_ping);
    EXPECT_TRUE(PressShortcut(PingKey()));
    EXPECT_TRUE(in_default.WaitUntilSatisfied());
    EXPECT_EQ("ok", RunInBackground(work(), work_only_->id(),
                                    "chrome.test.sendScriptResult('ok');"));
    EXPECT_FALSE(in_work.was_satisfied());
  }

  // The action's shortcut opens the active profile's popup.
  ShowWorkTab();
  extensions::ExtensionHostTestHelper popup(work(), work_only_->id());
  popup.RestrictToType(extensions::mojom::ViewType::kExtensionPopup);
  EXPECT_TRUE(PressShortcut(ActionKey()));
  extensions::ExtensionHost* host = popup.WaitForHostCompletedFirstLoad();
  ASSERT_TRUE(host);
  EXPECT_EQ(work(), host->browser_context());
  container()->GetActionForId(work_only_->id())->HidePopup();
}

// The audit's crash row 4: the action of an extension only Default has,
// clicked or its shortcut pressed while a Work tab is in front (here, in the
// moment before the toolbar follows the tab), runs nothing: Work has no
// ExtensionAction for it.
IN_PROC_BROWSER_TEST_F(KoanRealProfileExtensionsBrowserTest,
                       DefaultOnlyActionOnAWorkTabDoesNothing) {
  LoadExtensions();
  content::WebContents* work_tab = ShowWorkTab();
  ShowDefaultTab();
  ToolbarActionViewModel* default_action =
      container()->GetActionForId(default_only_->id());
  ASSERT_TRUE(default_action);

  // The Work tab comes to the front; the toolbar is still Default's.
  tabs()->ActivateTabAt(tabs()->GetIndexOfWebContents(work_tab));
  ASSERT_EQ(work_tab, tabs()->GetActiveWebContents());
  ASSERT_EQ(host(), profile_extensions()->profile());
  EXPECT_TRUE(ShowsOtherProfile(browser()));
  default_action->ExecuteUserAction(
      ToolbarActionViewModel::InvocationSource::kToolbarButton);
  PressShortcut(ActionKey());
  EXPECT_FALSE(default_action->IsShowingPopup());
  // Where it crashed (extension_action_runner.cc:137).
  extensions::ExtensionActionRunner* runner =
      extensions::ExtensionActionRunner::GetForWebContents(work_tab);
  ASSERT_TRUE(runner);
  EXPECT_EQ(extensions::ExtensionAction::ShowAction::kNone,
            runner->RunAction(default_only_.get(),
                              /*grant_tab_permissions=*/true));
  // Nor Both's Default copy on the Work tab.
  EXPECT_EQ(extensions::ExtensionAction::ShowAction::kNone,
            runner->RunAction(both_in_default_.get(),
                              /*grant_tab_permissions=*/true));
  EXPECT_TRUE(IsOtherProfilesExtension(work_tab, *default_only_));
  EXPECT_FALSE(IsOtherProfilesExtension(work_tab, *both_in_work_));

  // Then it follows; Default's action has no shortcut here any more.
  ASSERT_TRUE(WaitForShown(work()));
  EXPECT_FALSE(container()->GetActionForId(default_only_->id()));
  // (The window the container has now is Work's; the window itself, still
  // Default's, is another profile's than the tab.)
  EXPECT_FALSE(ShowsOtherProfile(profile_extensions()->window()));
  EXPECT_TRUE(ShowsOtherProfile(browser()));
  EXPECT_EQ(0, WindowsOf(work()));
}

// The audit's crash row 5: the extensions menu's site access on a Work tab
// (the menu is made for the window the toolbar has, Work's) doesn't CHECK,
// and the grant is Work's.
IN_PROC_BROWSER_TEST_F(KoanRealProfileExtensionsBrowserTest,
                       MenuSiteAccessOnAWorkTabLandsInWork) {
  LoadExtensions();
  extensions::ScriptingPermissionsModifier(work(), work_only_)
      .SetWithholdHostPermissions(true);
  content::WebContents* work_tab = ShowWorkTab();
  const GURL url = work_tab->GetLastCommittedURL();
  extensions::PermissionsManager* work_permissions =
      extensions::PermissionsManager::Get(work());
  ASSERT_EQ(extensions::PermissionsManager::UserSiteAccess::kOnClick,
            work_permissions->GetUserSiteAccess(*work_only_, url));

  MenuDelegate delegate(profile_extensions()->window());
  ExtensionsMenuViewModel menu(profile_extensions()->window(), &delegate);
  menu.GrantSiteAccess(work_only_->id(), url::Origin::Create(url));
  EXPECT_EQ(extensions::PermissionsManager::UserSiteAccess::kOnSite,
            work_permissions->GetUserSiteAccess(*work_only_, url));
  // Default never had it.
  EXPECT_FALSE(
      extensions::ExtensionRegistry::Get(host())->enabled_extensions().Contains(
          work_only_->id()));
}

// The audit's crash row 8 and the toolbar's CHECK behind it: Default's
// chrome.action.openPopup() while a Work tab is in front opens nothing (the
// toolbar is Work's) and doesn't crash.
IN_PROC_BROWSER_TEST_F(KoanRealProfileExtensionsBrowserTest,
                       OpenPopupApiOnAWorkTabOpensNothing) {
  LoadExtensions();
  content::WebContents* work_tab = ShowWorkTab();
  browser()->GetWindow()->Activate();
  EXPECT_TRUE(IsOtherProfilesTab(host(), work_tab));
  EXPECT_FALSE(IsOtherProfilesTab(work(), work_tab));
  // (A timed-out wait would fail the test: read it once.)
  base::RunLoop().RunUntilIdle();
  const bool active = browser()->GetWindow()->IsActive();
  const base::Value result =
      RunInBackground(host(), default_only_->id(),
                      "chrome.action.openPopup().then("
                      "() => chrome.test.sendScriptResult('opened'),"
                      "(e) => chrome.test.sendScriptResult(e.message));");
  EXPECT_NE("opened", result);
  // Past the active-window check (where the window could be made active), it
  // is the guard that refuses.
  if (active) {
    EXPECT_EQ("Extension does not have a popup on the active tab.", result);
  }
  EXPECT_FALSE(container()->GetActionForId(default_only_->id()));
}

// Upstream's post-install UI finds or makes a window of the extension's
// profile; a real profile's goes in Koan's window that shows its tab.
IN_PROC_BROWSER_TEST_F(KoanRealProfileExtensionsBrowserTest,
                       InstallUiStaysInTheHostWindow) {
  LoadExtensions();
  ShowWorkTab();
  EXPECT_EQ(browser(), FindWindowForProfile(work()));
  EXPECT_FALSE(FindWindowForProfile(host()));
  std::unique_ptr<ExtensionInstallUI> install_ui =
      ExtensionInstallUI::Create(work());
  install_ui->OnInstallSuccess(work_only_, nullptr);
  // (Upstream makes Work's window right away.)
  EXPECT_EQ(0, WindowsOf(work()));
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(0, WindowsOf(work()));
  // With Default in front, still this window (it has Work's tab).
  ShowDefaultTab();
  EXPECT_EQ(browser(), FindWindowForProfile(work()));
}

// Manage Extensions (the app menu's, and the extensions menu's through the
// window the toolbar has) opens the active Space's profile's page.
IN_PROC_BROWSER_TEST_F(KoanRealProfileExtensionsBrowserTest,
                       ManageExtensionsIsTheSpacesProfiles) {
  ShowWorkTab();
  chrome::ShowExtensions(profile_extensions()->window());
  content::WebContents* page = tabs()->GetActiveWebContents();
  EXPECT_EQ(GURL(chrome::kChromeUIExtensionsURL).host(),
            page->GetVisibleURL().host());
  EXPECT_EQ(work(), ProfileOf(page));

  ShowDefaultTab();
  chrome::ShowExtensions(browser());
  page = tabs()->GetActiveWebContents();
  EXPECT_EQ(GURL(chrome::kChromeUIExtensionsURL).host(),
            page->GetVisibleURL().host());
  EXPECT_EQ(host(), ProfileOf(page));
  EXPECT_EQ(0, WindowsOf(work()));
}

// Built-in uBlock Origin is on in every profile, a new real profile too.
class KoanRealProfileUBlockBrowserTest
    : public KoanRealProfileExtensionsBrowserTest {
 public:
  void SetUpDefaultCommandLine(base::CommandLine* command_line) override {
    KoanRealProfileExtensionsBrowserTest::SetUpDefaultCommandLine(command_line);
    command_line->RemoveSwitch(::switches::kDisableDefaultApps);
  }
};

IN_PROC_BROWSER_TEST_F(KoanRealProfileUBlockBrowserTest, OnInEveryProfile) {
  for (Profile* profile : {host(), work()}) {
    EXPECT_TRUE(base::test::RunUntil([&] {
      return extensions::ExtensionRegistry::Get(profile)
          ->enabled_extensions()
          .Contains(kUBlockOriginId);
    })) << profile->GetBaseName();
  }
  // Each its own copy, in the toolbar of its profile's tabs.
  ShowWorkTab();
  EXPECT_TRUE(container()->GetActionForId(kUBlockOriginId));
  ShowDefaultTab();
  EXPECT_TRUE(container()->GetActionForId(kUBlockOriginId));
}

// Off, the window's extensions are its own whatever the tab.
class KoanRealProfileExtensionsOffBrowserTest : public InProcessBrowserTest {
 public:
  KoanRealProfileExtensionsOffBrowserTest() {
    features_.InitAndDisableFeature(features::kKoanRealProfiles);
  }

 private:
  base::test::ScopedFeatureList features_;
};

IN_PROC_BROWSER_TEST_F(KoanRealProfileExtensionsOffBrowserTest, TheWindowsOwn) {
  KoanProfileExtensions* profile_extensions =
      KoanBrowserViewController::From(
          BrowserView::GetBrowserViewForBrowser(browser()))
          ->profile_extensions();
  EXPECT_EQ(browser()->GetProfile(), profile_extensions->profile());
  EXPECT_EQ(browser(), profile_extensions->window());
  content::WebContents* tab =
      browser()->GetTabStripModel()->GetActiveWebContents();
  EXPECT_FALSE(IsOtherProfilesTab(browser()->GetProfile(), tab));
  EXPECT_FALSE(ShowsOtherProfile(browser()));
  EXPECT_FALSE(FindWindowForProfile(browser()->GetProfile()));
  EXPECT_EQ(browser(), UnwrapProfileWindow(browser()));
}

}  // namespace koan
