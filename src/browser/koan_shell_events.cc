// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_shell_events.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/containers/fixed_flat_map.h"
#include "base/containers/flat_map.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_writer.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/ui/bookmarks/bookmark_utils_desktop.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_muted_utils.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/zoom/browser_window_zoom_observer.h"
#include "chrome/grit/generated_resources.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/browser/bookmark_node.h"
#include "components/bookmarks/browser/bookmark_utils.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "components/search_engines/template_url_service_observer.h"
#include "components/tabs/public/tab_interface.h"
#include "components/zoom/zoom_controller.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "koan/browser/koan_agent_scope.h"
#include "koan/browser/koan_agent_tabs.h"
#include "koan/browser/koan_command_ranking.h"
#include "koan/browser/koan_command_ranking_logic.h"
#include "koan/browser/koan_downloads.h"
#include "koan/browser/koan_pinned_tabs.h"
#include "koan/browser/koan_sidebar_prefs.h"
#include "koan/browser/koan_split_view.h"
#include "koan/browser/koan_window_buttons.h"
#include "koan/browser/remote/koan_remote_profile_shell.h"
#include "koan/browser/remote/koan_remote_shell.h"
#include "koan/browser/updates/koan_update_service.h"
#include "ui/base/mojom/window_open_disposition.mojom-shared.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"
#include "url/gurl.h"

namespace koan {

namespace {

// How long the core takes the new-tab bar as open after "koan-new-tab" without
// the shell's answer: a shell that dropped the event (reloading, hung) must
// not swallow the close-tab key for longer than this.
constexpr base::TimeDelta kNewTabBarConfirmTime = base::Seconds(3);

// The browser commands the URL bar can run, by the names the shell uses
// (shell/src/omnibox_commands.ts). The shell is privileged, but a short list
// keeps what it can trigger reviewable.
constexpr auto kCommands = base::MakeFixedFlatMap<std::string_view, int>({
    {"about-koan", IDC_ABOUT},
    {"bookmark-manager", IDC_SHOW_BOOKMARK_MANAGER},
    {"bookmark-tab", IDC_BOOKMARK_THIS_TAB},
    {"clear-browsing-data", IDC_CLEAR_BROWSING_DATA},
    {"close-other-tabs", IDC_WINDOW_CLOSE_OTHER_TABS},
    {"close-tab", IDC_CLOSE_TAB},
    {"copy-url", IDC_COPY_URL},
    {"devtools", IDC_DEV_TOOLS_TOGGLE},
    {"downloads", IDC_SHOW_DOWNLOADS},
    {"duplicate-tab", IDC_DUPLICATE_TAB},
    {"extensions", IDC_MANAGE_EXTENSIONS},
    {"find", IDC_FIND},
    {"fullscreen", IDC_FULLSCREEN},
    {"group-tab", IDC_WINDOW_GROUP_TAB},
    {"hard-reload", IDC_RELOAD_BYPASSING_CACHE},
    {"history", IDC_SHOW_HISTORY},
    {"import-data", IDC_IMPORT_SETTINGS},
    {"move-tab-to-new-window", IDC_MOVE_TAB_TO_NEW_WINDOW},
    {"mute-site", IDC_WINDOW_MUTE_SITE},
    {"new-incognito-window", IDC_NEW_INCOGNITO_WINDOW},
    {"new-window", IDC_NEW_WINDOW},
    {"next-tab", IDC_SELECT_NEXT_TAB},
    {"pin-tab", IDC_WINDOW_PIN_TAB},
    {"previous-tab", IDC_SELECT_PREVIOUS_TAB},
    {"print", IDC_PRINT},
    {"qr-code", IDC_QRCODE_GENERATOR},
    {"quit", IDC_EXIT},
    {"reload", IDC_RELOAD},
    {"reopen-closed-tab", IDC_RESTORE_TAB},
    {"save-page", IDC_SAVE_PAGE},
    {"settings", IDC_OPTIONS},
    {"split-view", IDC_NEW_SPLIT_TAB},
    {"task-manager", IDC_TASK_MANAGER_MAIN_MENU},
    {"toggle-sidebar", IDC_TOGGLE_VERTICAL_TABS_COLLAPSE},
    {"view-source", IDC_VIEW_SOURCE},
    {"zoom-in", IDC_ZOOM_PLUS},
    {"zoom-out", IDC_ZOOM_MINUS},
    {"zoom-reset", IDC_ZOOM_NORMAL},
});

// Not browser commands: back to the active pinned tab's pinned URL, and the
// active tab in or out of the tiles (koan_pinned_tabs.h).
constexpr char kResetPinnedTab[] = "reset-pinned-tab";
constexpr char kToggleTile[] = "toggle-essential";

// Agents (koan_agent_scope.h): stop the one in the active tab, stop all,
// turn back on the ones stop all paused, lend the active tab to the agent
// extension (the first, when several; the tab menu names each).
constexpr char kStopAgent[] = "stop-agent";
constexpr char kStopAllAgents[] = "stop-all-agents";
constexpr char kResumeAgents[] = "resume-agents";
constexpr char kLendTab[] = "lend-tab";

// Split view (koan_split_view.h): the active tab with the next one, side by
// side or stacked; the active split back to two tabs.
constexpr char kSplitTabs[] = "split-tabs";
constexpr char kSplitStacked[] = "split-stacked";
constexpr char kUnsplit[] = "unsplit";

// Forgets what the URL bar learned of command use (koan_command_ranking.h).
constexpr char kResetCommandRanking[] = "reset-command-ranking";

// "Connect over SSH...": the shell opens its own dialog; the core says only
// whether the window's profile could be made remote (not in Incognito).
constexpr char kConnectSsh[] = "connect-ssh";

// Updates (koan_update_service.h): About Koan is a browser command
// ("about-koan"); this one checks for updates first, then opens it.
constexpr char kCheckForUpdates[] = "check-for-updates";

// Moves the sidebar between left and right (koan.sidebar.on_right).
constexpr char kToggleSidebarPosition[] = "toggle-sidebar-position";

// Where the bookmarks panel opens a bookmark, by the names the shell uses
// (shell/src/bookmarks/bookmarks_panel.ts).
constexpr auto kDispositions =
    base::MakeFixedFlatMap<std::string_view, ui::mojom::WindowOpenDisposition>({
        {"background", ui::mojom::WindowOpenDisposition::kNewBackgroundTab},
        {"current", ui::mojom::WindowOpenDisposition::kCurrentTab},
        {"foreground", ui::mojom::WindowOpenDisposition::kNewForegroundTab},
        {"window", ui::mojom::WindowOpenDisposition::kNewWindow},
    });

class ShellEventsHandler;

// The default search engine's short name ("Brave"), or empty without one.
std::u16string SearchEngineName(Profile* profile) {
  const TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(profile);
  const TemplateURL* engine =
      service ? service->GetDefaultSearchProvider() : nullptr;
  return engine ? engine->AdjustedShortNameForLocaleDirection()
                : std::u16string();
}

base::flat_map<content::WebContents*, ShellEventsHandler*>& Handlers() {
  static base::NoDestructor<
      base::flat_map<content::WebContents*, ShellEventsHandler*>>
      handlers;
  return *handlers;
}

class ShellEventsHandler
    : public content::WebUIMessageHandler,
      public views::WidgetObserver,
      public TabStripModelObserver,
      public TemplateURLServiceObserver,
      public tabs::VerticalTabStripStateController::Delegate {
 public:
  ShellEventsHandler(BrowserWindowInterface* browser, BrowserCommands commands)
      : browser_(browser), commands_(std::move(commands)) {}
  ~ShellEventsHandler() override {
    remote_.reset();
    engine_observation_.Reset();
    sidebar_prefs_registrar_.RemoveAll();
    update_subscription_ = {};
    zoom_subscription_ = {};
    update_subscription_ = {};
    StopDrivingSidebar();
    StopWatchingTabs();
    downloads_.reset();
    Forget();
  }

  // content::WebUIMessageHandler:
  void RegisterMessages() override {
    web_ui()->RegisterMessageCallback(
        "koanShellReady", base::BindRepeating(&ShellEventsHandler::HandleReady,
                                              base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanCommandStates",
        base::BindRepeating(&ShellEventsHandler::HandleCommandStates,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanRunCommand",
        base::BindRepeating(&ShellEventsHandler::HandleRunCommand,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanRecordCommandUse",
        base::BindRepeating(&ShellEventsHandler::HandleRecordCommandUse,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanSetSidebarCollapsed",
        base::BindRepeating(&ShellEventsHandler::HandleSetSidebarCollapsed,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanSetSidebarWidth",
        base::BindRepeating(&ShellEventsHandler::HandleSetSidebarWidth,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanSetWindowButtonsHidden",
        base::BindRepeating(&ShellEventsHandler::HandleSetWindowButtonsHidden,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanSetWindowButtonsLayout",
        base::BindRepeating(&ShellEventsHandler::HandleSetWindowButtonsLayout,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanOpenBookmark",
        base::BindRepeating(&ShellEventsHandler::HandleOpenBookmark,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanDownloadCommand",
        base::BindRepeating(&ShellEventsHandler::HandleDownloadCommand,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanClosePinnedTab",
        base::BindRepeating(&ShellEventsHandler::HandleClosePinnedTab,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanResetPinnedTab",
        base::BindRepeating(&ShellEventsHandler::HandleResetPinnedTab,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanSetTabMuted",
        base::BindRepeating(&ShellEventsHandler::HandleSetTabMuted,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanSetSplitRatio",
        base::BindRepeating(&ShellEventsHandler::HandleSetSplitRatio,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanPlacePinnedTab",
        base::BindRepeating(&ShellEventsHandler::HandlePlacePinnedTab,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanRemoteConnect",
        base::BindRepeating(&ShellEventsHandler::HandleRemoteConnect,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanRemoteDisconnect",
        base::BindRepeating(&ShellEventsHandler::HandleRemoteDisconnect,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanRemoteReconnect",
        base::BindRepeating(&ShellEventsHandler::HandleRemoteReconnect,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanRemoteForgetHostKey",
        base::BindRepeating(&ShellEventsHandler::HandleRemoteForgetHostKey,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanSshReply", base::BindRepeating(&ShellEventsHandler::HandleSshReply,
                                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanSshHosts", base::BindRepeating(&ShellEventsHandler::HandleSshHosts,
                                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanNewTabBar",
        base::BindRepeating(&ShellEventsHandler::HandleNewTabBar,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "koanUpdateAction",
        base::BindRepeating(&ShellEventsHandler::HandleUpdateAction,
                            base::Unretained(this)));
  }

  void OnJavascriptAllowed() override {
    contents_ = web_ui()->GetWebContents();
    Handlers()[contents_] = this;
  }

  void OnJavascriptDisallowed() override {
    // The shell is gone (reloading, or its renderer crashed): ssh's prompts
    // wait for the next one (ShellSshPromptDelegate::kNoShellTimeout). A
    // host list still being read is for the old page's promises: dropped.
    remote_.reset();
    ssh_hosts_weak_factory_.InvalidateWeakPtrs();
    ssh_hosts_callbacks_.clear();
    // A shell that reloads asks again; until then the buttons show. Only the
    // window already observed: the contents may be on its way out, so its
    // native view is not asked for its window here.
    buttons_hidden_ = false;
    buttons_dx_ = 0;
    buttons_center_y_ = 0;
    widget_retries_ = 0;
    if (views::Widget* widget = widget_observation_.GetSource()) {
      SetWindowButtonsLayout(widget, false, 0, 0);
    }
    shell_reports_new_tab_bar_ = false;
    SetNewTabBarOpen(false);
    widget_observation_.Reset();
    engine_observation_.Reset();
    ranking_registrar_.RemoveAll();
    sidebar_prefs_registrar_.RemoveAll();
    update_subscription_ = {};
    zoom_subscription_ = {};
    update_subscription_ = {};
    StopDrivingSidebar();
    StopWatchingTabs();
    downloads_.reset();
    Forget();
  }

  // TabStripModelObserver: what the shell shows of pinned tabs (their pinned
  // URL, unloaded or not) can change with any of these; one message per
  // batch of changes, only when something did.
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override {
    SchedulePinnedTabs();
    ScheduleAgentTabs();  // A tab an agent drives may have come or gone.
    if (change.type() == TabStripModelChange::kInserted) {
      for (const auto& inserted : change.GetInsert()->contents) {
        CheckLoaded(inserted.tab);
      }
    } else if (change.type() == TabStripModelChange::kReplaced) {
      CheckLoaded(change.GetReplace()->tab);
    } else if (change.type() == TabStripModelChange::kRemoved) {
      for (const auto& removed : change.GetRemove()->contents) {
        loaded_.erase(removed.tab->GetHandle().raw_value());
      }
    }
  }
  void OnTabChangedAt(tabs::TabInterface* tab,
                      TabChangeType change_type) override {
    if (tab->IsPinned()) {
      SchedulePinnedTabs();
    }
    // A discard, or a restored or discarded tab starting to load.
    CheckLoaded(tab);
  }
  void OnTabPinnedStateChanged(tabs::TabInterface* tab, int index) override {
    SchedulePinnedTabs();
  }

  // TemplateURLServiceObserver: the default search engine's name, for the
  // URL bar's empty text ("koan-search-engine" {name}). Sent when it changes.
  void OnTemplateURLServiceChanged() override { SendSearchEngine(); }
  void OnTemplateURLServiceShuttingDown() override {
    engine_observation_.Reset();
  }

  // views::WidgetObserver: the window's state, for the caption buttons and
  // the room the header keeps for the traffic lights ("koan-window-state",
  // {maximized, fullscreen}). Sent when it changes. On macOS a fullscreen
  // transition ends with OnWidgetShowStateChanged(), the green button's too.
  void OnWidgetShowStateChanged(views::Widget* widget) override {
    SendWindowState(widget, /*force=*/false);
  }
  void OnWidgetBoundsChanged(views::Widget* widget,
                             const gfx::Rect& new_bounds) override {
    SendWindowState(widget, /*force=*/false);
  }
  // AppKit may show the buttons again when the window becomes key or main.
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override {
    ApplyWindowButtons();
  }
  void OnWidgetDestroying(views::Widget* widget) override {
    widget_observation_.Reset();
  }

  // tabs::VerticalTabStripStateController::Delegate: the shell animates the
  // sidebar itself, so a collapse request takes effect at once. The
  // controller calls this once from SetDelegate() and again from its
  // destructor, with a callback that does nothing.
  void SetCollapsedStateUpdatedCallback(
      base::RepeatingCallback<void(bool)> callback) override {
    if (set_collapsed_) {
      sidebar_ = nullptr;
      collapse_subscription_ = {};
      mode_subscription_ = {};
    }
    set_collapsed_ = std::move(callback);
  }
  bool IsCollapsing() override { return false; }
  void RequestCollapse(bool collapse) override {
    if (set_collapsed_) {
      set_collapsed_.Run(collapse);
    }
  }

  void Fire(const char* event) { FireWebUIListener(event, base::Value()); }

  // Copies the active page's URL and tells the shell, which confirms it.
  // False when there is nothing to copy.
  bool CopyUrl() {
    if (!commands_.is_enabled.Run(IDC_COPY_URL)) {
      return false;
    }
    commands_.execute.Run(IDC_COPY_URL);
    Fire("koan-url-copied");
    return true;
  }

  // "Stop all agents" ran in `window` and paused `paused` agent extensions:
  // the shell of that window says so, where it confirms a copied URL.
  void OnAgentsStopped(BrowserWindowInterface* window, int paused) {
    if (window == browser_ && IsJavascriptAllowed()) {
      FireWebUIListener("koan-agents-stopped", base::Value(paused));
    }
  }

  // The close-tab key while the URL bar is open for a tab not made yet: the
  // shell closes the bar, as Esc does, and no tab closes. False otherwise.
  bool CloseNewTabBar() {
    if (!new_tab_bar_open_ || !IsJavascriptAllowed()) {
      return false;
    }
    SetNewTabBarOpen(false);
    Fire("koan-close-new-tab-bar");
    return true;
  }

  // Ctrl+T, File > New Tab: the shell opens the URL bar for a new tab. A
  // shell that reports the bar (see HandleReady) is taken to have it open
  // from here, so a close key that comes before its "koanNewTabBar" [true]
  // closes the bar too; the shell answers the event with its state, and an
  // answer that doesn't come within kNewTabBarConfirmTime drops the guess.
  bool OpenNewTabBar() {
    if (!IsJavascriptAllowed()) {
      return false;
    }
    if (shell_reports_new_tab_bar_) {
      SetNewTabBarOpen(true);
      new_tab_bar_expiry_.Start(
          FROM_HERE, kNewTabBarConfirmTime,
          base::BindOnce(&ShellEventsHandler::SetNewTabBarOpen,
                         base::Unretained(this), false));
    }
    Fire("koan-new-tab");
    return true;
  }

  void ShowBookmarkEditor(const GURL& url, bool already_bookmarked) {
    FireWebUIListener(
        "koan-bookmark-editor",
        base::Value(base::DictValue()
                        .Set("url", url.spec())
                        .Set("alreadyBookmarked", already_bookmarked)));
  }

 private:
  // "koanShellReady" [reportsNewTabBar]: the shell's document is ready. A
  // shell that sends "koanNewTabBar" for every open and close says so (it
  // does when load-time koanNewTabBarCore is set); an older one sends no
  // argument.
  void HandleReady(const base::ListValue& args) {
    // A reloaded shell has no bar open.
    SetNewTabBarOpen(false);
    shell_reports_new_tab_bar_ =
        !args.empty() && args[0].is_bool() && args[0].GetBool();
    AllowJavascript();
    DriveSidebar();
    WatchSidebarPrefs();
    WatchTabs();
    WatchSearchEngine();
    WatchZoom();
    WatchCommandRanking();
    WatchDownloads();
    WatchRemote();
    WatchUpdates();
    widget_retries_ = 0;
    WatchWidget();
  }

  // Observes the shell's window and sends its state. The shell's contents
  // may not be in a window yet when the shell is ready (a window that opens
  // compact): then it tries again shortly, so a hide request made before the
  // window exists is applied once it does (ApplyWindowButtons()).
  void WatchWidget() {
    if (!IsJavascriptAllowed()) {
      return;
    }
    views::Widget* widget = ShellWidget();
    if (!widget) {
      if (widget_retries_++ < kWidgetRetries) {
        base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
            FROM_HERE,
            base::BindOnce(&ShellEventsHandler::WatchWidget,
                           weak_factory_.GetWeakPtr()),
            kWidgetRetryDelay);
      }
      return;
    }
    if (!widget_observation_.IsObservingSource(widget)) {
      widget_observation_.Reset();
      widget_observation_.Observe(widget);
    }
    SendWindowState(widget, /*force=*/true);
  }

  // "koanNewTabBar" [open]: the URL bar opened for a new tab (Ctrl+T, "+ New
  // Tab") or closed; also the shell's answer to "koan-new-tab".
  void HandleNewTabBar(const base::ListValue& args) {
    if (!IsJavascriptAllowed()) {
      return;
    }
    SetNewTabBarOpen(!args.empty() && args[0].is_bool() && args[0].GetBool());
  }

  // The core's idea of the shell's new-tab bar; any change ends the wait for
  // the shell to confirm a guessed "open".
  void SetNewTabBarOpen(bool open) {
    new_tab_bar_expiry_.Stop();
    new_tab_bar_open_ = open;
  }

  // Pinned tabs ---------------------------------------------------------------

  void WatchTabs() {
    TabStripModel* model = browser_ ? browser_->GetTabStripModel() : nullptr;
    if (model && !watching_tabs_) {
      model->AddObserver(this);
      watching_tabs_ = true;
      // A tile turned on or off changes no tab strip state.
      pinned_subscription_ =
          koan::AddPinnedTabsChangedCallback(base::BindRepeating(
              &ShellEventsHandler::SchedulePinnedTabs, base::Unretained(this)));
      agent_subscription_ =
          koan::AddAgentTabsChangedCallback(base::BindRepeating(
              &ShellEventsHandler::ScheduleAgentTabs, base::Unretained(this)));
      agents_stopped_subscription_ =
          koan::AddAgentsStoppedCallback(base::BindRepeating(
              &ShellEventsHandler::OnAgentsStopped, base::Unretained(this)));
    }
    pinned_tabs_ = base::Value();  // The shell is new: send in full.
    SendPinnedTabs();
    agent_tabs_ = base::Value();
    SendAgentTabs();
    loaded_.clear();
    if (model) {
      for (tabs::TabInterface* tab : *model) {
        CheckLoaded(tab);
      }
    }
  }

  void StopWatchingTabs() {
    if (watching_tabs_ && browser_ && browser_->GetTabStripModel()) {
      browser_->GetTabStripModel()->RemoveObserver(this);
    }
    watching_tabs_ = false;
    pinned_subscription_ = {};
    agent_subscription_ = {};
    agents_stopped_subscription_ = {};
    agent_capture_.RunAndReset();
    loaded_.clear();
    load_changes_.clear();
  }

  // Loaded pages --------------------------------------------------------------

  // Whether each tab holds a page, as last sent: the shell gives a tab a
  // webview only while it does, or while it is the active tab. A webview
  // shows its tab, and a shown tab that isn't loaded loads, so a webview for
  // every restored tab would load them all and override Chromium's restore
  // policy (BackgroundTabLoadingPolicy loads at most 20, by recency and
  // memory); and after a discard Surface Embed doesn't follow the tab to its
  // next page, so its webview has to be made anew. Only tabs whose state
  // changed are sent.
  // Note: .agents/notes/features/session-restore.md
  void CheckLoaded(tabs::TabInterface* tab) {
    if (!tab || !tab->GetContents() || !watching_tabs_) {
      return;
    }
    const int32_t id = tab->GetHandle().raw_value();
    const bool loaded = !koan::IsTabUnloaded(tab);
    auto [it, inserted] = loaded_.try_emplace(id, loaded);
    if (!inserted && it->second == loaded) {
      return;
    }
    it->second = loaded;
    load_changes_[id] = loaded;
    if (load_changes_.size() == 1) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&ShellEventsHandler::SendLoadChanges,
                                    weak_factory_.GetWeakPtr()));
    }
  }

  // "koan-tab-pages" {loaded: [id], unloaded: [id]}, by handle: the tabs
  // whose page came or went since the last message (every tab in the first
  // one).
  void SendLoadChanges() {
    if (!IsJavascriptAllowed() || load_changes_.empty()) {
      load_changes_.clear();
      return;
    }
    base::ListValue loaded;
    base::ListValue unloaded;
    for (const auto& [id, is_loaded] : load_changes_) {
      (is_loaded ? loaded : unloaded).Append(base::NumberToString(id));
    }
    load_changes_.clear();
    FireWebUIListener("koan-tab-pages",
                      base::Value(base::DictValue()
                                      .Set("loaded", std::move(loaded))
                                      .Set("unloaded", std::move(unloaded))));
  }

  void SchedulePinnedTabs() {
    if (pinned_tabs_scheduled_ || !IsJavascriptAllowed()) {
      return;
    }
    pinned_tabs_scheduled_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&ShellEventsHandler::SendPinnedTabs,
                                  weak_factory_.GetWeakPtr()));
  }

  // "koan-pinned-tabs" [{id, pinnedUrl, unloaded, tile}] for the window's
  // pinned tabs, in order (tiles first). `id` is the tab's handle, the first
  // half of its tab strip API node id.
  void SendPinnedTabs() {
    pinned_tabs_scheduled_ = false;
    TabStripModel* model = browser_ ? browser_->GetTabStripModel() : nullptr;
    if (!IsJavascriptAllowed() || !model) {
      return;
    }
    base::ListValue tabs;
    for (int i = 0; i < model->IndexOfFirstNonPinnedTab(); ++i) {
      tabs::TabInterface* tab = model->GetTabAtIndex(i);
      tabs.Append(
          base::DictValue()
              .Set("id", base::NumberToString(tab->GetHandle().raw_value()))
              .Set("pinnedUrl", koan::GetPinnedUrl(tab).spec())
              .Set("unloaded", koan::IsTabUnloaded(tab))
              .Set("tile", koan::IsPinnedTile(tab)));
    }
    base::Value value(std::move(tabs));
    if (value == pinned_tabs_) {
      return;
    }
    pinned_tabs_ = value.Clone();
    FireWebUIListener("koan-pinned-tabs", value);
  }

  // Agent tabs ----------------------------------------------------------------

  void ScheduleAgentTabs() {
    if (agent_tabs_scheduled_ || !IsJavascriptAllowed()) {
      return;
    }
    agent_tabs_scheduled_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&ShellEventsHandler::SendAgentTabs,
                                  weak_factory_.GetWeakPtr()));
  }

  // "koan-agent-tabs" [id] for the window's tabs an agent drives
  // (koan_agent_tabs.h), by handle. While there is one, the shell's own
  // contents count as captured (hidden: the shell page sees no change), so
  // its window keeps its compositor visible when minimized
  // (WebContentsViewAura's VideoCaptureLock). Without that a minimized
  // window draws no frames, and an agent's screenshot of a background tab
  // never returns: SurfaceEmbed keeps the tab's surface alive for capture,
  // but only the window's compositor produces it.
  // Note: .agents/notes/features/agents.md
  void SendAgentTabs() {
    agent_tabs_scheduled_ = false;
    if (!IsJavascriptAllowed() || !browser_ || !browser_->GetTabStripModel()) {
      return;
    }
    base::ListValue tabs;
    const std::set<content::WebContents*> agent_contents =
        koan::GetAgentWebContents();
    if (!agent_contents.empty()) {
      std::set<int32_t> handles;
      for (content::WebContents* wc : agent_contents) {
        tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(wc);
        if (tab && tab->GetBrowserWindowInterface() == browser_) {
          handles.insert(tab->GetHandle().raw_value());
        }
      }
      for (int32_t handle : handles) {
        tabs.Append(base::NumberToString(handle));
      }
    }
    if (tabs.empty()) {
      agent_capture_.RunAndReset();
    } else if (!agent_capture_ && contents_) {
      agent_capture_ = contents_->IncrementCapturerCount(
          gfx::Size(), /*stay_hidden=*/true, /*stay_awake=*/false,
          /*is_activity=*/false);
    }
    base::Value value(std::move(tabs));
    if (value == agent_tabs_) {
      return;
    }
    agent_tabs_ = value.Clone();
    FireWebUIListener("koan-agent-tabs", value);
  }

  // The window's tab with handle `id` (a string), or null.
  tabs::TabInterface* FindTab(const base::Value& id) {
    int32_t handle = 0;
    TabStripModel* model = browser_ ? browser_->GetTabStripModel() : nullptr;
    if (!model || !id.is_string() ||
        !base::StringToInt(id.GetString(), &handle)) {
      return nullptr;
    }
    for (tabs::TabInterface* tab : *model) {
      if (tab->GetHandle().raw_value() == handle) {
        return tab;
      }
    }
    return nullptr;
  }

  // The active tab, when it is pinned and shows another page than its pinned
  // one (the URL bar's "Back to pinned page").
  tabs::TabInterface* ActivePinnedTabAwayFromHome() {
    TabStripModel* model = browser_ ? browser_->GetTabStripModel() : nullptr;
    tabs::TabInterface* tab = model ? model->GetActiveTab() : nullptr;
    if (!tab || !tab->IsPinned()) {
      return nullptr;
    }
    const GURL pinned_url = koan::GetPinnedUrl(tab);
    const GURL& url = tab->GetContents()->GetLastCommittedURL();
    return pinned_url.is_valid() &&
                   pinned_url.GetWithoutRef() != url.GetWithoutRef()
               ? tab
               : nullptr;
  }

  // [id]: a pinned tab's close button or middle click.
  void HandleClosePinnedTab(const base::ListValue& args) {
    tabs::TabInterface* tab = args.empty() ? nullptr : FindTab(args[0]);
    if (tab && tab->IsPinned()) {
      koan::ClosePinnedTab(browser_, tab);
      SchedulePinnedTabs();
    }
  }

  // [id]: back to the pinned URL.
  void HandleResetPinnedTab(const base::ListValue& args) {
    tabs::TabInterface* tab = args.empty() ? nullptr : FindTab(args[0]);
    if (tab && tab->IsPinned()) {
      koan::ResetPinnedTab(tab);
    }
  }

  // [id, muted]: the speaker on a tab row, as Chrome's tab audio indicator
  // (the tab's alert states then say kAudioMuting).
  void HandleSetTabMuted(const base::ListValue& args) {
    tabs::TabInterface* tab = args.size() < 2 ? nullptr : FindTab(args[0]);
    std::optional<bool> muted =
        args.size() < 2 ? std::nullopt : args[1].GetIfBool();
    if (tab && muted && tab->GetContents()) {
      SetTabAudioMuted(tab->GetContents(), *muted,
                       TabMutedReason::kAudioIndicator, std::string());
    }
  }

  // [id, ratio]: the split's divider let go; `ratio` is its first pane's
  // share.
  void HandleSetSplitRatio(const base::ListValue& args) {
    tabs::TabInterface* tab = args.size() < 2 ? nullptr : FindTab(args[0]);
    std::optional<double> ratio =
        args.size() < 2 ? std::nullopt : args[1].GetIfDouble();
    if (tab && ratio) {
      koan::SetSplitRatio(browser_, tab, *ratio);
    }
  }

  // Split view's commands, from the URL bar or Zen's keys.
 public:
  bool RunSplitCommand(int command_id) {
    switch (command_id) {
      case kSplitSideBySideCommand:
      case kSplitStackedCommand:
        // Nothing to pair with: Chromium's new split, with its tab picker.
        if (!koan::SplitActiveTab(browser_,
                                  command_id == kSplitStackedCommand) &&
            commands_.is_enabled.Run(IDC_NEW_SPLIT_TAB)) {
          commands_.execute.Run(IDC_NEW_SPLIT_TAB);
        }
        return true;
      case kUnsplitCommand:
        koan::UnsplitActiveTab(browser_);
        return true;
      default:
        return false;
    }
  }

 private:
  // [id, tile, index]: a drop on the tiles, or a tile's drop among the pinned
  // rows (koan::PlacePinnedTab). The core's answer is the next
  // "koan-pinned-tabs" and the tab strip's own events; a refused drop (the
  // tiles are full) gets one anyway, so the shell puts the row back.
  void HandlePlacePinnedTab(const base::ListValue& args) {
    tabs::TabInterface* tab = args.size() < 3 ? nullptr : FindTab(args[0]);
    if (!tab || !args[1].is_bool() || !args[2].is_int()) {
      return;
    }
    koan::PlacePinnedTab(browser_, tab, args[1].GetBool(), args[2].GetInt());
    pinned_tabs_ = base::Value();
    SchedulePinnedTabs();
  }

  // The active tab, when the URL bar's "Add to / Remove from Essentials" can
  // act on it: a tile, or a tab that can become one.
  content::WebContents* ActiveContents() {
    TabStripModel* model = browser_ ? browser_->GetTabStripModel() : nullptr;
    return model ? model->GetActiveWebContents() : nullptr;
  }

  tabs::TabInterface* ActiveTabForTileToggle() {
    TabStripModel* model = browser_ ? browser_->GetTabStripModel() : nullptr;
    tabs::TabInterface* tab = model ? model->GetActiveTab() : nullptr;
    return tab && (koan::IsPinnedTile(tab) || koan::CanBePinnedTile(tab))
               ? tab
               : nullptr;
  }

  // Search engine -------------------------------------------------------------

  void WatchSearchEngine() {
    TemplateURLService* service =
        browser_
            ? TemplateURLServiceFactory::GetForProfile(browser_->GetProfile())
            : nullptr;
    if (service && !engine_observation_.IsObservingSource(service)) {
      engine_observation_.Reset();
      engine_observation_.Observe(service);
    }
    search_engine_.reset();  // The shell is new: send it.
    SendSearchEngine();
  }

  void SendSearchEngine() {
    if (!IsJavascriptAllowed() || !browser_) {
      return;
    }
    std::u16string name = SearchEngineName(browser_->GetProfile());
    if (name == search_engine_) {
      return;
    }
    search_engine_ = name;
    FireWebUIListener("koan-search-engine",
                      base::Value(base::DictValue().Set("name", name)));
  }

  // Zoom ----------------------------------------------------------------------

  // The active tab's zoom, now and whenever it or the active tab changes:
  // upstream's per-window zoom observer, which also drives Chrome's zoom page
  // action and bubble.
  void WatchZoom() {
    if (auto* observer =
            browser_ ? BrowserWindowZoomObserver::From(browser_) : nullptr) {
      zoom_subscription_ =
          observer->RegisterZoomChangedCallback(base::BindRepeating(
              &ShellEventsHandler::SendZoom, base::Unretained(this)));
    }
    SendZoom(/*can_show_bubble=*/false);
  }

  // "koan-zoom" {percent, isDefault, changed}: `changed` is a zoom the user
  // just made on this tab (Chrome would show its bubble), not a tab switch.
  void SendZoom(bool can_show_bubble) {
    tabs::TabInterface* tab = browser_ && IsJavascriptAllowed()
                                  ? browser_->GetActiveTabInterface()
                                  : nullptr;
    auto* zoom = tab ? zoom::ZoomController::FromWebContents(tab->GetContents())
                     : nullptr;
    if (!zoom) {
      return;
    }
    FireWebUIListener("koan-zoom",
                      base::Value(base::DictValue()
                                      .Set("percent", zoom->GetZoomPercent())
                                      .Set("isDefault", zoom->IsAtDefaultZoom())
                                      .Set("changed", can_show_bubble)));
  }

  // Command ranking ----------------------------------------------------------

  // The profile's learned command ranking ("koan-command-ranking" {id:
  // score}), sent when the shell connects and whenever it changes, from any
  // window. In Incognito the pref service is an overlay that reads the
  // regular profile's.
  void WatchCommandRanking() {
    PrefService* prefs =
        browser_ ? browser_->GetProfile()->GetPrefs() : nullptr;
    if (prefs && ranking_registrar_.IsEmpty()) {
      ranking_registrar_.Init(prefs);
      ranking_registrar_.Add(
          kCommandRankingPref,
          base::BindRepeating(&ShellEventsHandler::SendCommandRanking,
                              base::Unretained(this)));
    }
    SendCommandRanking();
  }

  void SendCommandRanking() {
    if (!IsJavascriptAllowed() || !browser_) {
      return;
    }
    FireWebUIListener(
        "koan-command-ranking",
        browser_->GetProfile()->GetPrefs()->GetValue(kCommandRankingPref));
  }

  // Learning is for the user's own profile: an off-the-record one changes
  // nothing (its writes would stay in memory, or worse, show in the regular
  // profile's ranking).
  PrefService* WritableRankingPrefs() {
    Profile* profile = browser_ ? browser_->GetProfile() : nullptr;
    return profile && !profile->IsOffTheRecord() ? profile->GetPrefs()
                                                 : nullptr;
  }

  // [used, [passedOver...]]: one engagement with the URL bar (used is "" when
  // the user opened a result, not a command).
  void HandleRecordCommandUse(const base::ListValue& args) {
    PrefService* prefs = WritableRankingPrefs();
    if (!prefs || args.size() < 2 || !args[0].is_string() ||
        !args[1].is_list()) {
      return;
    }
    std::optional<std::string_view> used;
    if (!args[0].GetString().empty() &&
        args[0].GetString() != kResetCommandRanking) {
      used = args[0].GetString();
    }
    std::vector<std::string> passed_over;
    for (const base::Value& id : args[1].GetList()) {
      if (id.is_string() && id.GetString() != kResetCommandRanking) {
        passed_over.push_back(id.GetString());
      }
    }
    base::DictValue ranking = prefs->GetDict(kCommandRankingPref).Clone();
    if (command_ranking::ApplyEngagement(ranking, used, passed_over)) {
      prefs->SetDict(kCommandRankingPref, std::move(ranking));
    }
  }

  // SSH remote profile
  // ---------------------------------------------------------

  // The window's profile's SSH remote (#445): "koan-remote" (the dot) and
  // "koan-ssh-prompts" (ssh's questions), sent in full to a new shell and
  // again on every change. Note: .agents/notes/features/remote-profiles.md
  void WatchRemote() {
    if (!browser_) {
      return;
    }
    if (!remote_) {
      remote_ = koan::ConnectRemoteProfileShell(
          browser_->GetProfile(),
          base::BindRepeating(&ShellEventsHandler::SendRemote,
                              base::Unretained(this)),
          base::BindRepeating(&ShellEventsHandler::SendSshPrompts,
                              base::Unretained(this)));
    }
    // The shell is new: send in full.
    remote_state_ = base::Value();
    remote_prompts_ = base::Value();
    SendRemote();
    SendSshPrompts();
  }

  void SendRemote() {
    if (!IsJavascriptAllowed() || !remote_) {
      return;
    }
    base::Value state = remote_->State();
    if (state == remote_state_) {
      return;
    }
    remote_state_ = state.Clone();
    FireWebUIListener("koan-remote", state);
  }

  // Sent only when the list changed, so an open dialog isn't redrawn for
  // nothing.
  void SendSshPrompts() {
    if (!IsJavascriptAllowed() || !remote_) {
      return;
    }
    base::Value prompts = remote_->Prompts();
    if (prompts == remote_prompts_) {
      return;
    }
    const bool new_question = HasNewQuestion(prompts, remote_prompts_);
    remote_prompts_ = prompts.Clone();
    FlashForPrompts(prompts, new_question);
    FireWebUIListener("koan-ssh-prompts", prompts);
  }

  // Whether `now` has a prompt that waits for an answer (not a notice) and
  // that `before` didn't have.
  static bool HasNewQuestion(const base::Value& now,
                             const base::Value& before) {
    if (!now.is_list()) {
      return false;
    }
    for (const base::Value& prompt : now.GetList()) {
      const base::DictValue* dict = prompt.GetIfDict();
      if (!dict || !IsQuestion(*dict)) {
        continue;
      }
      const std::optional<int> id = dict->FindInt("id");
      const bool seen =
          before.is_list() &&
          std::ranges::any_of(before.GetList(), [&](const base::Value& old) {
            return old.is_dict() && old.GetDict().FindInt("id") == id;
          });
      if (!seen) {
        return true;
      }
    }
    return false;
  }

  static bool IsQuestion(const base::DictValue& prompt) {
    const std::string* kind = prompt.FindString("kind");
    return kind && *kind != "notice";
  }

  // ssh waits for the user and none of the profile's windows is active: the
  // window asks for attention as Chromium's own windows do
  // (BrowserView::FlashFrame(): the frame's widget). It stops when the
  // window is activated (where the platform does that) or no question is
  // left. Only where views implement it at 159: X11's urgency hint, not
  // Wayland or the Mac.
  void FlashForPrompts(const base::Value& prompts, bool new_question) {
    views::Widget* widget = views::Widget::GetTopLevelWidgetForNativeView(
        web_ui()->GetWebContents()->GetNativeView());
    if (!widget) {
      return;
    }
    const bool any_question =
        prompts.is_list() &&
        std::ranges::any_of(prompts.GetList(), [](const base::Value& prompt) {
          return prompt.is_dict() && IsQuestion(prompt.GetDict());
        });
    if (!any_question) {
      if (flashing_) {
        flashing_ = false;
        widget->FlashFrame(false);
      }
      return;
    }
    if (new_question && !ProfileHasActiveWindow()) {
      flashing_ = true;
      widget->FlashFrame(true);
    }
  }

  // Whether a window of this window's profile (its Incognito's included) is
  // the active one.
  bool ProfileHasActiveWindow() const {
    if (!browser_) {
      return false;
    }
    Profile* profile = browser_->GetProfile()->GetOriginalProfile();
    bool active = false;
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* browser) {
          if (browser->GetProfile()->GetOriginalProfile() == profile &&
              browser->IsActive()) {
            active = true;
            return false;
          }
          return true;
        });
    return active;
  }

  // [callbackId, destination] -> "" when the profile is now remote with it
  // (or reconnects to it), else why not (RemoteConnectRefusalName(); the
  // shell writes the sentence). The destination is checked here; the
  // shell's own check is only for its message at once.
  void HandleRemoteConnect(const base::ListValue& args) {
    if (args.empty() || !args[0].is_string()) {
      return;
    }
    AllowJavascript();
    const base::expected<std::string, koan::remote::RemoteConnectRefusal>
        destination = koan::remote::ParseRemoteConnectArgs(args);
    koan::remote::RemoteConnectRefusal refusal =
        koan::remote::RemoteConnectRefusal::kUnavailable;
    if (!destination.has_value()) {
      refusal = destination.error();
    } else if (remote_) {
      refusal = remote_->Connect(destination.value());
    }
    ResolveJavascriptCallback(
        args[0], base::Value(koan::remote::RemoteConnectRefusalName(refusal)));
  }

  // []: "Stop using <host>".
  void HandleRemoteDisconnect(const base::ListValue&) {
    if (remote_) {
      remote_->Disconnect();
    }
  }

  // []: the dot's Reconnect.
  void HandleRemoteReconnect(const base::ListValue&) {
    if (remote_) {
      remote_->Reconnect();
    }
  }

  // []: the dot's "Forget the saved key for <host>". The core decides which
  // host and file, from its own state; the shell names neither.
  void HandleRemoteForgetHostKey(const base::ListValue&) {
    if (remote_) {
      remote_->ForgetHostKey();
    }
  }

  // [callbackId, id, action, answer?] -> "" when ssh got the answer, else
  // why not (SshReplyRefusalName()): the shell shows the prompt again. The
  // answer is never logged; RemoteProfileShell::Reply() checks every
  // argument.
  void HandleSshReply(const base::ListValue& args) {
    if (args.empty() || !args[0].is_string()) {
      return;
    }
    AllowJavascript();
    const koan::remote::SshReplyRefusal refusal =
        remote_ ? remote_->Reply(args) : koan::remote::SshReplyRefusal::kGone;
    ResolveJavascriptCallback(
        args[0], base::Value(koan::remote::SshReplyRefusalName(refusal)));
  }

  // [callbackId] -> [alias]: the Host aliases of the user's ssh config, for
  // the Connect over SSH picker. Requests made while a read is under way
  // share its result; a result that comes after the shell reloaded is
  // dropped (OnJavascriptDisallowed()).
  void HandleSshHosts(const base::ListValue& args) {
    if (args.empty() || !args[0].is_string()) {
      return;
    }
    AllowJavascript();
    // More waiting promises than any shell needs: the rest get no hosts.
    constexpr size_t kMaxWaiting = 16;
    if (ssh_hosts_callbacks_.size() >= kMaxWaiting) {
      ResolveJavascriptCallback(args[0], base::Value(base::ListValue()));
      return;
    }
    ssh_hosts_callbacks_.push_back(args[0].GetString());
    if (ssh_hosts_callbacks_.size() > 1) {
      return;
    }
    koan::ListSshConfigHosts(base::BindOnce(
        &ShellEventsHandler::OnSshHosts, ssh_hosts_weak_factory_.GetWeakPtr()));
  }

  void OnSshHosts(std::vector<std::string> hosts) {
    std::vector<std::string> callbacks = std::move(ssh_hosts_callbacks_);
    ssh_hosts_callbacks_.clear();
    if (!IsJavascriptAllowed()) {
      return;
    }
    base::ListValue list;
    for (std::string& host : hosts) {
      list.Append(std::move(host));
    }
    const base::Value value(std::move(list));
    for (const std::string& callback_id : callbacks) {
      ResolveJavascriptCallback(base::Value(callback_id), value);
    }
  }

  // Drives the window's sidebar state and sends it now and on every change.
  void DriveSidebar() {
    if (!sidebar_ && browser_) {
      sidebar_ = tabs::VerticalTabStripStateController::From(browser_);
      if (sidebar_) {
        sidebar_->SetDelegate(this);
        collapse_subscription_ =
            sidebar_->RegisterOnCollapseChanged(base::BindRepeating(
                &ShellEventsHandler::SendSidebarState, base::Unretained(this)));
        mode_subscription_ =
            sidebar_->RegisterOnModeChanged(base::BindRepeating(
                &ShellEventsHandler::KeepTabsVertical, base::Unretained(this)));
        KeepTabsVertical(sidebar_);
      }
    }
    if (sidebar_) {
      SendSidebarState(sidebar_->GetCollapseState());
    }
  }

  // Koan's tabs are always in the sidebar, so upstream's tab strip mode stays
  // vertical: its collapse command (and key) is enabled only then, and its
  // menus say "below". Chrome's Settings can still pick "Top"; this undoes it.
  void KeepTabsVertical(tabs::VerticalTabStripStateController* controller) {
    if (!controller->ShouldDisplayVerticalTabs()) {
      controller->SetVerticalTabsEnabled(true);
    }
  }

  void StopDrivingSidebar() {
    collapse_subscription_ = {};
    mode_subscription_ = {};
    if (sidebar_) {
      sidebar_->SetDelegate(nullptr);
      sidebar_ = nullptr;
    }
    set_collapsed_.Reset();
  }

  void SendSidebarState(tabs::VerticalTabStripCollapseState state) {
    if (!IsJavascriptAllowed()) {
      return;
    }
    FireWebUIListener(
        "koan-sidebar",
        base::Value(base::DictValue().Set(
            "collapsed",
            state != tabs::VerticalTabStripCollapseState::kExpanded)));
  }

  // [collapsed]: the shell's sidebar button (it shows the change at once).
  void HandleSetSidebarCollapsed(const base::ListValue& args) {
    if (args.empty() || !args[0].is_bool() || !sidebar_) {
      return;
    }
    sidebar_->RequestCollapse(args[0].GetBool());
  }

  // Profile prefs for sidebar placement and width: observed across windows and
  // settings changes ("koan-sidebar-layout" {onRight, width}).
  void WatchSidebarPrefs() {
    PrefService* prefs =
        browser_ ? browser_->GetProfile()->GetPrefs() : nullptr;
    if (prefs && sidebar_prefs_registrar_.IsEmpty()) {
      sidebar_prefs_registrar_.Init(prefs);
      auto cb = base::BindRepeating(&ShellEventsHandler::SendSidebarLayout,
                                    base::Unretained(this));
      sidebar_prefs_registrar_.Add(kSidebarOnRightPref, cb);
      sidebar_prefs_registrar_.Add(kSidebarWidthPref, cb);
    }
    SendSidebarLayout();
  }

  void SendSidebarLayout() {
    if (!IsJavascriptAllowed() || !browser_) {
      return;
    }
    PrefService* prefs = browser_->GetProfile()->GetPrefs();
    FireWebUIListener(
        "koan-sidebar-layout",
        base::Value(base::DictValue()
                        .Set("onRight", prefs->GetBoolean(kSidebarOnRightPref))
                        .Set("width", ClampSidebarWidth(prefs->GetInteger(
                                          kSidebarWidthPref)))));
  }

  // [width]: user resized the sidebar or double-clicked the resizer (0).
  void HandleSetSidebarWidth(const base::ListValue& args) {
    PrefService* prefs =
        browser_ ? browser_->GetProfile()->GetPrefs() : nullptr;
    if (!prefs || args.empty()) {
      return;
    }
    const std::optional<double> raw = args[0].GetIfDouble();
    if (!raw || !std::isfinite(*raw)) {
      return;
    }
    const int width = ClampSidebarWidth(static_cast<int>(std::lround(
        std::clamp(*raw, -1.0, static_cast<double>(kSidebarMaxWidth)))));
    if (prefs->GetInteger(kSidebarWidthPref) != width) {
      prefs->SetInteger(kSidebarWidthPref, width);
    }
  }

  // [hidden]: the shell hides the window's buttons (macOS's traffic lights)
  // while compact mode keeps the sidebar out of view, and shows them with the
  // peeking sidebar, whose header has room for them (Zen, Arc). They stay in
  // fullscreen, where AppKit shows them in its title strip, above the window.
  void HandleSetWindowButtonsHidden(const base::ListValue& args) {
    if (args.empty() || !args[0].is_bool()) {
      return;
    }
    buttons_hidden_ = args[0].GetBool();
    ApplyWindowButtons();
  }

  // [hidden, offsetX, centerY]: hides/shows macOS traffic lights and positions
  // them in the sidebar header or inside the peeking floating card.
  void HandleSetWindowButtonsLayout(const base::ListValue& args) {
    if (args.size() < 3 || !args[0].is_bool() || !args[1].is_int() ||
        !args[2].is_int()) {
      return;
    }
    buttons_hidden_ = args[0].GetBool();
    buttons_dx_ = std::clamp(args[1].GetInt(), 0, 32);
    buttons_center_y_ = std::clamp(args[2].GetInt(), 0, 64);
    ApplyWindowButtons();
  }

  // On the observed window only (WatchWidget()), which also re-applies the
  // request once the window exists.
  void ApplyWindowButtons() {
    if (views::Widget* widget = widget_observation_.GetSource()) {
      SetWindowButtonsLayout(widget, buttons_hidden_ && !widget->IsFullscreen(),
                             buttons_dx_, buttons_center_y_);
    }
  }

  views::Widget* ShellWidget() {
    content::WebContents* contents =
        web_ui() ? web_ui()->GetWebContents() : nullptr;
    return contents ? views::Widget::GetTopLevelWidgetForNativeView(
                          contents->GetNativeView())
                    : nullptr;
  }

  void SendWindowState(views::Widget* widget, bool force) {
    ApplyWindowButtons();  // Fullscreen shows them (cheap when unchanged).
    if (!IsJavascriptAllowed()) {
      return;
    }
    const bool maximized = widget->IsMaximized();
    const bool fullscreen = widget->IsFullscreen();
    if (!force && maximized == maximized_ && fullscreen == fullscreen_) {
      return;
    }
    maximized_ = maximized;
    fullscreen_ = fullscreen;
    FireWebUIListener("koan-window-state",
                      base::Value(base::DictValue()
                                      .Set("maximized", maximized)
                                      .Set("fullscreen", fullscreen)));
  }

  // [callbackId] -> {name: enabled} for every command in kCommands.
  void HandleCommandStates(const base::ListValue& args) {
    if (args.empty() || !args[0].is_string()) {
      return;
    }
    AllowJavascript();
    base::DictValue states;
    for (const auto& [name, id] : kCommands) {
      states.Set(name, commands_.is_enabled.Run(id));
    }
    states.Set(kResetPinnedTab, !!ActivePinnedTabAwayFromHome());
    states.Set(kToggleTile, !!ActiveTabForTileToggle());
    const bool split = browser_ && browser_->GetActiveTabInterface() &&
                       browser_->GetActiveTabInterface()->IsSplit();
    states.Set(kSplitTabs, !!browser_);
    states.Set(kSplitStacked, !!browser_);
    states.Set(kUnsplit, split);
    content::WebContents* active = ActiveContents();
    states.Set(kStopAgent, koan::IsHeldByAgent(active));
    states.Set(kStopAllAgents, koan::AnyAgentsToStop());
    states.Set(kResumeAgents, koan::HasPausedAgents());
    // The command doesn't name the extension: with more than one, the tab
    // menu's "Let <extension> use this tab" is how to choose.
    states.Set(kLendTab, active && !koan::IsHeldByAgent(active) &&
                             koan::GetAgentExtensions(active).size() == 1);
    PrefService* ranking_prefs = WritableRankingPrefs();
    states.Set(
        kResetCommandRanking,
        ranking_prefs && !ranking_prefs->GetDict(kCommandRankingPref).empty());
    // Shown wherever the profile could be made remote; where Koan can't run
    // tunnels (a Flatpak without the ssh-auth socket) the dialog says so.
    states.Set(kConnectSsh,
               browser_ && !browser_->GetProfile()->IsOffTheRecord());
    states.Set(kToggleSidebarPosition, !!browser_);
    // Checks for updates now, then opens About Koan.
    states.Set(kCheckForUpdates, !!browser_);
    ResolveJavascriptCallback(args[0], states);
  }

  // [name]. Unknown names and disabled commands do nothing.
  void HandleRunCommand(const base::ListValue& args) {
    if (args.empty() || !args[0].is_string()) {
      return;
    }
    if (args[0].GetString() == kResetPinnedTab) {
      if (tabs::TabInterface* tab = ActivePinnedTabAwayFromHome()) {
        koan::ResetPinnedTab(tab);
      }
      return;
    }
    if (args[0].GetString() == kToggleTile) {
      if (tabs::TabInterface* tab = ActiveTabForTileToggle()) {
        // Out of the tiles, it becomes the first pinned row.
        koan::PlacePinnedTab(
            browser_, tab, !koan::IsPinnedTile(tab),
            koan::IsPinnedTile(tab) ? 0 : koan::kMaxPinnedTiles);
      }
      return;
    }
    if (args[0].GetString() == kSplitTabs) {
      RunSplitCommand(kSplitSideBySideCommand);
      return;
    }
    if (args[0].GetString() == kSplitStacked) {
      RunSplitCommand(kSplitStackedCommand);
      return;
    }
    if (args[0].GetString() == kUnsplit) {
      RunSplitCommand(kUnsplitCommand);
      return;
    }
    if (args[0].GetString() == kResetCommandRanking) {
      if (PrefService* prefs = WritableRankingPrefs()) {
        prefs->ClearPref(kCommandRankingPref);
      }
      return;
    }
    if (args[0].GetString() == kStopAgent) {
      koan::StopAgentsInTab(ActiveContents());
      return;
    }
    if (args[0].GetString() == kStopAllAgents) {
      koan::StopAllAgents(browser_);
      return;
    }
    if (args[0].GetString() == kResumeAgents) {
      koan::ResumeAgents();
      return;
    }
    if (args[0].GetString() == kLendTab) {
      content::WebContents* active = ActiveContents();
      std::vector<koan::AgentExtension> agents =
          koan::GetAgentExtensions(active);
      if (active && !koan::IsHeldByAgent(active) && agents.size() == 1) {
        koan::LendTab(agents.front().id, active);
      }
      return;
    }
    if (args[0].GetString() == kCheckForUpdates) {
      koan::updates::CheckForAbout();
      if (commands_.is_enabled.Run(IDC_ABOUT)) {
        commands_.execute.Run(IDC_ABOUT);
      }
      return;
    }
    if (args[0].GetString() == kToggleSidebarPosition) {
      if (PrefService* prefs =
              browser_ ? browser_->GetProfile()->GetPrefs() : nullptr) {
        prefs->SetBoolean(kSidebarOnRightPref,
                          !prefs->GetBoolean(kSidebarOnRightPref));
      }
      return;
    }
    auto it = kCommands.find(args[0].GetString());
    if (it != kCommands.end() && it->second == IDC_COPY_URL) {
      CopyUrl();
    } else if (it != kCommands.end() && commands_.is_enabled.Run(it->second)) {
      commands_.execute.Run(it->second);
    }
  }

  // [id, disposition]: opens a bookmark the way Chrome's bookmark surfaces
  // do (a bookmark navigation, not a typed one), so history and the URL bar
  // rank it as one. `id` is the node's model id as a string (the bookmarks
  // API's `legacy.id`: its UUIDs are its own, not the model's). A folder
  // opens nothing.
  // Downloads ----------------------------------------------------------------

  // The footer's downloads button and its list (koan_downloads.h): a fresh
  // shell gets the list in full, then changes.
  void WatchDownloads() {
    if (!browser_) {
      return;
    }
    downloads_.reset();
    downloads_ = koan::WatchDownloads(
        browser_->GetProfile(),
        base::BindRepeating(&ShellEventsHandler::SendDownloads,
                            weak_factory_.GetWeakPtr()));
  }

  void SendDownloads(base::Value downloads) {
    if (IsJavascriptAllowed()) {
      FireWebUIListener("koan-downloads", downloads);
    }
  }

  // "koanDownloadCommand" [id, command] from the downloads list.
  void HandleDownloadCommand(const base::ListValue& args) {
    if (args.size() < 2 || !args[0].is_string() || !args[1].is_string() ||
        !downloads_) {
      return;
    }
    downloads_->RunCommand(args[0].GetString(), args[1].GetString());
  }

  // Updates ------------------------------------------------------------------

  // The shell's update banner (koan_update_service.h): "koan-update" with
  // the updater's state on every change, and the shell's actions back. An
  // Incognito window starts nothing and hears nothing: no check runs for it
  // and no notice shows in it.
  void WatchUpdates() {
    if (!browser_ || browser_->GetProfile()->IsOffTheRecord()) {
      return;
    }
    // The first normal shell window starts the update check (the first a
    // minute later, then at most every 6 hours).
    koan::updates::OnShellReady();
    if (!update_subscription_) {
      update_subscription_ =
          koan::updates::AddShellObserver(base::BindRepeating(
              &ShellEventsHandler::SendUpdateState, base::Unretained(this)));
    }
    SendUpdateState();
  }

  void SendUpdateState() {
    if (!IsJavascriptAllowed()) {
      return;
    }
    Profile* profile = browser_ ? browser_->GetProfile() : nullptr;
    FireWebUIListener("koan-update",
                      base::Value(koan::updates::GetShellUpdateState(profile)));
  }

  // [action]: the shell's update action (install, restart, dismiss, ...),
  // strictly validated by the service (RunShellAction()).
  void HandleUpdateAction(const base::ListValue& args) {
    if (args.size() != 1 || !args[0].is_string()) {
      return;
    }
    koan::updates::RunShellAction(browser_, args[0].GetString());
  }

  void HandleOpenBookmark(const base::ListValue& args) {
    int64_t id = 0;
    if (args.size() < 2 || !args[0].is_string() || !args[1].is_string() ||
        !base::StringToInt64(args[0].GetString(), &id) || !browser_) {
      return;
    }
    auto disposition = kDispositions.find(args[1].GetString());
    bookmarks::BookmarkModel* model =
        BookmarkModelFactory::GetForBrowserContext(browser_->GetProfile());
    if (disposition == kDispositions.end() || !model || !model->loaded()) {
      return;
    }
    const bookmarks::BookmarkNode* node =
        bookmarks::GetBookmarkNodeByID(model, id);
    if (!node || !node->is_url()) {
      return;
    }
    bookmarks::OpenAllIfAllowed(browser_, {node}, disposition->second);
  }

  void Forget() {
    if (contents_) {
      auto it = Handlers().find(contents_.get());
      if (it != Handlers().end() && it->second == this) {
        Handlers().erase(it);
      }
      contents_ = nullptr;
    }
  }

  // The window. The handler lives no longer than it.
  raw_ptr<BrowserWindowInterface> browser_;
  const BrowserCommands commands_;
  // The window's sidebar state while the shell listens; null once the
  // controller is gone (it tells its delegate as it goes).
  raw_ptr<tabs::VerticalTabStripStateController> sidebar_ = nullptr;
  base::RepeatingCallback<void(bool)> set_collapsed_;
  base::CallbackListSubscription collapse_subscription_;
  base::CallbackListSubscription mode_subscription_;
  base::CallbackListSubscription zoom_subscription_;
  base::CallbackListSubscription update_subscription_;
  bool maximized_ = false;
  // The window's own fullscreen (macOS's green button too), as last sent.
  bool fullscreen_ = false;
  // What the shell asked for ("koanSetWindowButtonsHidden" /
  // "koanSetWindowButtonsLayout").
  bool buttons_hidden_ = false;
  int buttons_dx_ = 0;
  int buttons_center_y_ = 0;
  // WatchWidget()'s tries while the shell's contents has no window yet.
  static constexpr int kWidgetRetries = 50;
  static constexpr base::TimeDelta kWidgetRetryDelay = base::Milliseconds(100);
  int widget_retries_ = 0;
  // Whether the shell's URL bar is open for a new tab: as the shell said, or
  // (until it answers) as the core guessed when it sent "koan-new-tab".
  bool new_tab_bar_open_ = false;
  // Whether the shell reports the bar's state ("koanShellReady" [true]); only
  // then does the core guess.
  bool shell_reports_new_tab_bar_ = false;
  base::OneShotTimer new_tab_bar_expiry_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::ScopedObservation<TemplateURLService, TemplateURLServiceObserver>
      engine_observation_{this};
  PrefChangeRegistrar ranking_registrar_;
  PrefChangeRegistrar sidebar_prefs_registrar_;
  // What the shell was last sent of the search engine's name.
  std::optional<std::u16string> search_engine_;
  // The shell's contents, while it listens. Not owned.
  raw_ptr<content::WebContents> contents_ = nullptr;
  bool watching_tabs_ = false;
  base::CallbackListSubscription pinned_subscription_;
  bool pinned_tabs_scheduled_ = false;
  // What the shell was last sent of pinned tabs.
  base::Value pinned_tabs_;
  base::CallbackListSubscription agent_subscription_;
  base::CallbackListSubscription agents_stopped_subscription_;
  bool agent_tabs_scheduled_ = false;
  // What the shell was last sent of agent tabs.
  base::Value agent_tabs_;
  // The shell's hidden capturer while an agent drives a tab here.
  base::ScopedClosureRunner agent_capture_;
  // Whether each tab holds a page, by handle, as the shell knows it; and the
  // changes not sent yet.
  base::flat_map<int32_t, bool> loaded_;
  base::flat_map<int32_t, bool> load_changes_;
  std::unique_ptr<DownloadsWatcher> downloads_;
  // The window's profile's SSH remote, while the shell listens.
  std::unique_ptr<koan::RemoteProfileShell> remote_;
  // What the shell was last sent of it.
  base::Value remote_state_;
  base::Value remote_prompts_;
  // The window asks for attention for one of ssh's questions.
  bool flashing_ = false;
  // The shell's promises waiting for the ssh config's hosts.
  std::vector<std::string> ssh_hosts_callbacks_;
  base::WeakPtrFactory<ShellEventsHandler> weak_factory_{this};
  // For the host list's read only: invalidated when the shell goes, so its
  // result can't resolve a promise of the next page.
  base::WeakPtrFactory<ShellEventsHandler> ssh_hosts_weak_factory_{this};
};

}  // namespace

std::unique_ptr<content::WebUIMessageHandler> CreateShellEventsHandler(
    BrowserWindowInterface* browser,
    content::WebUIDataSource* source,
    BrowserCommands commands) {
  auto* sidebar = tabs::VerticalTabStripStateController::From(browser);
  source->AddBoolean("koanSidebarCollapsed", sidebar && sidebar->IsCollapsed());
  PrefService* prefs = browser->GetProfile()->GetPrefs();
  // This core reads and writes koan.sidebar.on_right / koan.sidebar.width and
  // sends "koan-sidebar-layout".
  source->AddBoolean("koanSidebarLayoutCore", true);
  source->AddBoolean("koanSidebarOnRight",
                     prefs->GetBoolean(kSidebarOnRightPref));
  source->AddInteger("koanSidebarWidth",
                     ClampSidebarWidth(prefs->GetInteger(kSidebarWidthPref)));
  // This core takes "koanSetWindowButtonsHidden" and
  // "koanSetWindowButtonsLayout" and sends "fullscreen" in
  // "koan-window-state"; a shell loaded into an older core must not send them
  // (an unknown message is fatal).
  source->AddBoolean("koanWindowButtons", true);
  source->AddBoolean("koanWindowButtonsLayout", true);
  // The URL bar's empty text, "Search $1 or type a URL", as the Views omnibox
  // says it (upstream's searchbox says "Google" whatever the engine is); the
  // shell fills in the default engine's name ("koan-search-engine").
  source->AddLocalizedString("koanSearchBoxHint", IDS_OMNIBOX_PLACEHOLDER_TEXT);
  source->AddString("koanSearchEngine",
                    SearchEngineName(browser->GetProfile()));
  // An Incognito window: the shell marks it.
  source->AddBoolean("koanIncognito",
                     browser->GetProfile()->IsIncognitoProfile());
  // The shell's SSH remote UI talks to this core ("koan-remote"); a shell
  // loaded into a binary without it may use its development stand-in
  // (shell/src/remote/remote_mock.ts).
  source->AddBoolean("koanRemoteCore", true);
  // This core takes "koanNewTabBar"; a shell loaded into an older binary
  // doesn't send it.
  source->AddBoolean("koanNewTabBarCore", true);
  // The URL bar's learned command ranking, as JSON {id: score}, so the first
  // keystroke already uses it; "koan-command-ranking" sends changes.
  source->AddString("koanCommandRanking",
                    base::WriteJson(browser->GetProfile()->GetPrefs()->GetDict(
                                        kCommandRankingPref))
                        .value_or("{}"));
  // "Resume agents" must not turn on an extension the user turned on and
  // off again in chrome://extensions meanwhile.
  WatchPausedAgents(browser->GetProfile());
  return std::make_unique<ShellEventsHandler>(browser, std::move(commands));
}

bool OpenUrlBarForNewTab(content::WebContents* shell_contents) {
  auto it = Handlers().find(shell_contents);
  if (it == Handlers().end()) {
    return false;
  }
  return it->second->OpenNewTabBar();
}

bool CloseNewTabBar(content::WebContents* shell_contents) {
  auto it = Handlers().find(shell_contents);
  return it != Handlers().end() && it->second->CloseNewTabBar();
}

bool RunSplitCommand(content::WebContents* shell_contents, int command_id) {
  auto it = Handlers().find(shell_contents);
  return it != Handlers().end() && it->second->RunSplitCommand(command_id);
}

bool ToggleBookmarksPanel(content::WebContents* shell_contents) {
  auto it = Handlers().find(shell_contents);
  if (it == Handlers().end()) {
    return false;
  }
  it->second->Fire("koan-toggle-bookmarks");
  return true;
}

bool CopyUrl(content::WebContents* shell_contents) {
  auto it = Handlers().find(shell_contents);
  return it != Handlers().end() && it->second->CopyUrl();
}

bool ShowBookmarkEditor(content::WebContents* shell_contents,
                        const GURL& url,
                        bool already_bookmarked) {
  auto it = Handlers().find(shell_contents);
  if (it == Handlers().end()) {
    return false;
  }
  it->second->ShowBookmarkEditor(url, already_bookmarked);
  return true;
}

}  // namespace koan
