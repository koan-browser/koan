// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_SHELL_EVENTS_H_
#define KOAN_BROWSER_KOAN_SHELL_EVENTS_H_

#include <memory>

#include "base/functional/callback.h"
#include "content/public/browser/web_ui_message_handler.h"

class BrowserWindowInterface;
class GURL;

namespace content {
class WebContents;
class WebUIDataSource;
}  // namespace content

namespace koan {

// The window's browser commands (chrome/app/chrome_command_ids.h), supplied by
// the WebUI controller, which knows the window.
struct BrowserCommands {
  base::RepeatingCallback<bool(int command_id)> is_enabled;
  base::RepeatingCallback<void(int command_id)> execute;
};

// Messages between the core and the shell. Core to shell: WebUI listener
// events, once the shell says "koanShellReady" ("koan-new-tab",
// "koan-toggle-bookmarks", "koan-search-engine" {name},
// "koan-window-state" {maximized, fullscreen}, "koan-sidebar" {collapsed},
// "koan-sidebar-layout" {onRight, width}, "koan-zoom" {percent, isDefault,
// changed}, "koan-url-copied",
// "koan-agents-stopped" paused (koan_agent_scope.h),
// "koan-pinned-tabs" [{id, pinnedUrl, unloaded, tile}], "koan-agent-tabs"
// [id] (koan_agent_tabs.h), "koan-tab-pages" {loaded: [id], unloaded: [id]}
// (which tabs hold a page; the shell gives only those and the active tab a
// webview), "koan-command-ranking" {id: score} (koan_command_ranking.h),
// "koan-downloads" (koan_downloads.h), "koan-update" {kind, channel, version,
// notesUrl, downloadUrl, flatpakCommand, percent, canInstall, agentActive,
// error} (koan_update_service.h; never to an Incognito window). Shell to core:
// the URL bar's commands, "koanCommandStates" (which of them are enabled now),
// "koanRunCommand" (run one by name) and "koanRecordCommandUse" [used,
// [passedOver]] (one engagement, for the ranking), and
// "koanSetSidebarCollapsed" [collapsed], "koanSetSidebarWidth" [width],
// "koanSetWindowButtonsHidden" [hidden], "koanSetWindowButtonsLayout"
// [hidden, offsetX, centerY] (koan_window_buttons.h), "koanOpenBookmark"
// [id, disposition] from the bookmarks panel, "koanClosePinnedTab" [id],
// "koanResetPinnedTab" [id] and "koanPlacePinnedTab" [id, tile, index]
// (koan_pinned_tabs.h), "koanSetTabMuted" [id, muted] (a tab row's speaker),
// "koanDownloadCommand" [id, command] (koan_downloads.h),
// "koanSetSplitRatio" [id, ratio] (koan_split_view.h),
// "koanUpdateAction" [action] (koan_update_service.h). Only
// the commands named in koan_shell_events.cc can be run this way.
//
// SSH remote profiles (#445, koan_remote_profile_shell.h): "koan-remote"
// {remote, available, canConnect, sandboxed, host, state, waiting, failure,
// detail, savedKey, savedKeyFile, overriddenBy, removedExtensions} and
// "koan-ssh-prompts" [{id, kind, host, text, fingerprint}] to the shell;
// "koanRemoteConnect" [callbackId, destination] -> "" or why not,
// "koanRemoteDisconnect", "koanRemoteReconnect", "koanRemoteForgetHostKey",
// "koanSshReply" [callbackId, id, "answer" | "cancel" |
// "yes" | "no", answer] -> "" or why not, and "koanSshHosts" [callbackId] ->
// [alias] from it. Every argument is checked in the core
// (koan_remote_shell.h); ssh's text is sanitized there and is untrusted text
// in the shell. The prompt list is sent only when it changed; a new question
// while none of the profile's windows is active flashes the window's frame.
//
// Compact mode (the sidebar hidden) is upstream's vertical tab strip collapse
// state (VerticalTabStripStateController): per window, saved with the session,
// new windows take the last one's, and Chromium's toggle command drives it,
// on Zen's key Ctrl+S / Cmd+S (koan_accelerators.h). The handler is that
// controller's delegate while the shell listens, and keeps upstream's tab
// strip mode vertical, which that command needs. Its state when the shell
// loads is in `source`'s load-time data ("koanSidebarCollapsed"), along with
// "koanSidebarLayoutCore", "koanSidebarOnRight", and "koanSidebarWidth", so
// the first frame is already right.
// Note: .agents/notes/features/compact-mode.md
std::unique_ptr<content::WebUIMessageHandler> CreateShellEventsHandler(
    BrowserWindowInterface* browser,
    content::WebUIDataSource* source,
    BrowserCommands commands);

// Ctrl+T: asks the shell in `shell_contents` to open the URL bar for a new
// tab ("koan-new-tab"); the tab is created only when something is picked.
// False when no shell listens there (Chromium then opens a tab as usual).
bool OpenUrlBarForNewTab(content::WebContents* shell_contents);

// Ctrl+W / Cmd+W while the shell in `shell_contents` has its URL bar open for
// a new tab that doesn't exist yet (it says so with "koanNewTabBar"): asks it
// to close the bar ("koan-close-new-tab-bar"), as Esc does, so the tab behind
// the bar stays. False otherwise (the key closes the active tab).
// Note: .agents/notes/features/url-bar.md
bool CloseNewTabBar(content::WebContents* shell_contents);

// Zen's split keys (koan_split_view.h's command ids): runs one in the window
// of the shell in `shell_contents`. False when `command_id` isn't one or no
// shell listens there.
// Note: .agents/notes/features/split-view.md
bool RunSplitCommand(content::WebContents* shell_contents, int command_id);

// Ctrl+Shift+B: asks the shell in `shell_contents` to open its bookmarks
// panel, or close it when open ("koan-toggle-bookmarks"). False when no
// shell listens there.
// Note: .agents/notes/features/bookmarks.md
bool ToggleBookmarksPanel(content::WebContents* shell_contents);

// Ctrl+Shift+C: copies the active page's URL and asks the shell in
// `shell_contents` to confirm it ("koan-url-copied"). False when no shell
// listens there or there is nothing to copy.
bool CopyUrl(content::WebContents* shell_contents);

// Ctrl+D and the URL bar's star, after the core has bookmarked the page:
// asks the shell in `shell_contents` to show its bookmark editor for `url`
// ("koan-bookmark-editor" {url, alreadyBookmarked}), in place of Chrome's
// bookmark bubble. False when no shell listens there.
// Note: .agents/notes/features/bookmarks.md
bool ShowBookmarkEditor(content::WebContents* shell_contents,
                        const GURL& url,
                        bool already_bookmarked);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SHELL_EVENTS_H_
