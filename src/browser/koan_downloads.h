// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_DOWNLOADS_H_
#define KOAN_BROWSER_KOAN_DOWNLOADS_H_

#include <memory>
#include <string>
#include <string_view>

#include "base/functional/callback.h"
#include "chrome/browser/ui/unload_controller.h"  // nogncheck
#include "ui/gfx/native_ui_types.h"

class BrowserWindowInterface;

class Profile;

namespace base {
class Value;
}

namespace koan {

// The shell's downloads: the button at the foot of the sidebar and its list.
// Chrome's toolbar download bubble is a Views bubble Webium has no toolbar
// for, so the shell draws its own, from the same per-profile model the bubble
// uses (DownloadBubbleUpdateService: which downloads, in which order, the
// last 24 hours) and the same per-row model (DownloadBubbleRowViewInfo: the
// status, the progress bar, which actions a row offers). Warnings that need a
// decision, and everything older, are Chrome's chrome://downloads.
//
// Sends "koan-downloads" {count, percent, certain, warning, items: [{id,
// name, status, state, percent, paused, warning, review, open, actions:
// [{command, label}], primary: {command, label} | null}]} through `send`
// when the shell connects and after every change, at most once per task and
// only when something changed: while nothing downloads, nothing is sent.
// Note: .agents/notes/features/library.md
class DownloadsWatcher {
 public:
  virtual ~DownloadsWatcher() = default;

  // Runs `command` ("open", "show", "pause", "resume", "cancel", "discard",
  // "keep", "retry") on the download with GUID `id`, only if its row offers
  // that command now (as Chrome's bubble would). False if it doesn't.
  virtual bool RunCommand(std::string_view id, std::string_view command) = 0;
};

std::unique_ptr<DownloadsWatcher> WatchDownloads(
    Profile* profile,
    base::RepeatingCallback<void(base::Value)> send);

// Closing the last window (or quitting) with downloads that would be
// cancelled: Chrome's own dialog ("Download is in progress"), over `parent`.
// Webium leaves WebUIBrowserWindow::ConfirmBrowserCloseWithPendingDownloads()
// unimplemented, which never answers, so the window could not close at all.
//
// After "Exit", finishes closing `browser` if Webium's close flow stalled:
// Webium closes the tabs synchronously inside the dialog's answer, while that
// answer still holds UnloadController's weak pointers, so UnloadController
// never posts the task that completes the close, and the window's Browser
// (and with it the process) stays alive, windowless. BrowserView doesn't
// stall: its second close request calls OnWindowClosing() itself.
void ConfirmCloseWithDownloads(BrowserWindowInterface* browser,
                               gfx::NativeWindow parent,
                               int download_count,
                               UnloadController::DownloadCloseType dialog_type,
                               base::OnceCallback<void(bool)> callback);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_DOWNLOADS_H_
