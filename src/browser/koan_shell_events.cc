// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/koan_shell_events.h"

#include <string_view>
#include <utility>

#include "base/containers/fixed_flat_map.h"
#include "base/containers/flat_map.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/values.h"
#include "chrome/app/chrome_command_ids.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace koan {

namespace {

// The browser commands the URL bar can run, by the names the shell uses
// (shell/src/omnibox_commands.ts). The shell is privileged, but a short list
// keeps what it can trigger reviewable.
constexpr auto kCommands = base::MakeFixedFlatMap<std::string_view, int>({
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
    {"view-source", IDC_VIEW_SOURCE},
    {"zoom-in", IDC_ZOOM_PLUS},
    {"zoom-out", IDC_ZOOM_MINUS},
    {"zoom-reset", IDC_ZOOM_NORMAL},
});

class ShellEventsHandler;

base::flat_map<content::WebContents*, ShellEventsHandler*>& Handlers() {
  static base::NoDestructor<
      base::flat_map<content::WebContents*, ShellEventsHandler*>>
      handlers;
  return *handlers;
}

class ShellEventsHandler : public content::WebUIMessageHandler,
                           public views::WidgetObserver {
 public:
  explicit ShellEventsHandler(BrowserCommands commands)
      : commands_(std::move(commands)) {}
  ~ShellEventsHandler() override { Forget(); }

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
  }

  void OnJavascriptAllowed() override {
    contents_ = web_ui()->GetWebContents();
    Handlers()[contents_] = this;
  }

  void OnJavascriptDisallowed() override {
    widget_observation_.Reset();
    Forget();
  }

  // views::WidgetObserver: the window's state, for the caption buttons
  // ("koan-window-state", {maximized}). Sent when it changes.
  void OnWidgetShowStateChanged(views::Widget* widget) override {
    SendWindowState(widget, /*force=*/false);
  }
  void OnWidgetBoundsChanged(views::Widget* widget,
                             const gfx::Rect& new_bounds) override {
    SendWindowState(widget, /*force=*/false);
  }
  void OnWidgetDestroying(views::Widget* widget) override {
    widget_observation_.Reset();
  }

  void Fire(const char* event) { FireWebUIListener(event, base::Value()); }

 private:
  void HandleReady(const base::ListValue&) {
    AllowJavascript();
    views::Widget* widget = views::Widget::GetTopLevelWidgetForNativeView(
        web_ui()->GetWebContents()->GetNativeView());
    if (!widget) {
      return;
    }
    if (!widget_observation_.IsObservingSource(widget)) {
      widget_observation_.Reset();
      widget_observation_.Observe(widget);
    }
    SendWindowState(widget, /*force=*/true);
  }

  void SendWindowState(views::Widget* widget, bool force) {
    if (!IsJavascriptAllowed()) {
      return;
    }
    const bool maximized = widget->IsMaximized();
    if (!force && maximized == maximized_) {
      return;
    }
    maximized_ = maximized;
    FireWebUIListener("koan-window-state", base::Value(base::DictValue().Set(
                                               "maximized", maximized)));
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
    ResolveJavascriptCallback(args[0], states);
  }

  // [name]. Unknown names and disabled commands do nothing.
  void HandleRunCommand(const base::ListValue& args) {
    if (args.empty() || !args[0].is_string()) {
      return;
    }
    auto it = kCommands.find(args[0].GetString());
    if (it != kCommands.end() && commands_.is_enabled.Run(it->second)) {
      commands_.execute.Run(it->second);
    }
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

  const BrowserCommands commands_;
  bool maximized_ = false;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  // The shell's contents, while it listens. Not owned.
  raw_ptr<content::WebContents> contents_ = nullptr;
};

}  // namespace

std::unique_ptr<content::WebUIMessageHandler> CreateShellEventsHandler(
    BrowserCommands commands) {
  return std::make_unique<ShellEventsHandler>(std::move(commands));
}

bool OpenUrlBarForNewTab(content::WebContents* shell_contents) {
  auto it = Handlers().find(shell_contents);
  if (it == Handlers().end()) {
    return false;
  }
  it->second->Fire("koan-new-tab");
  return true;
}

}  // namespace koan
