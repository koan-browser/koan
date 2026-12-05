// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_SHELL_EVENTS_H_
#define KOAN_BROWSER_KOAN_SHELL_EVENTS_H_

#include <memory>

#include "base/functional/callback.h"
#include "content/public/browser/web_ui_message_handler.h"

namespace content {
class WebContents;
}

namespace koan {

// The window's browser commands (chrome/app/chrome_command_ids.h), supplied by
// the WebUI controller, which knows the window.
struct BrowserCommands {
  base::RepeatingCallback<bool(int command_id)> is_enabled;
  base::RepeatingCallback<void(int command_id)> execute;
};

// Messages between the core and the shell. Core to shell: WebUI listener
// events, once the shell says "koanShellReady" ("koan-new-tab",
// "koan-window-state" {maximized}). Shell to core: the URL bar's
// commands, "koanCommandStates" (which of them are enabled now) and
// "koanRunCommand" (run one by name). Only the commands named in
// koan_shell_events.cc can be run this way.
std::unique_ptr<content::WebUIMessageHandler> CreateShellEventsHandler(
    BrowserCommands commands);

// Ctrl+T: asks the shell in `shell_contents` to open the URL bar for a new
// tab ("koan-new-tab"); the tab is created only when something is picked.
// False when no shell listens there (Chromium then opens a tab as usual).
bool OpenUrlBarForNewTab(content::WebContents* shell_contents);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SHELL_EVENTS_H_
