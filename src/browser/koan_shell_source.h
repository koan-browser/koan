// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_SHELL_SOURCE_H_
#define KOAN_BROWSER_KOAN_SHELL_SOURCE_H_

#include <initializer_list>
#include <optional>
#include <string>

#include "base/callback_list.h"
#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "ui/base/webui/resource_path.h"

namespace content {
class WebContents;
class WebUIDataSource;
}  // namespace content

namespace views {
class Widget;
}  // namespace views

namespace koan {

// Starting Koan with --koan-shell-source=<folder> serves the shell's files
// (chrome://webui-browser) from that folder instead of from the binary, so a
// shell change needs a reload, not a build. A file the folder doesn't have
// (generated Mojo bindings, strings) still comes from the binary. Off unless
// the switch is given; every build has it, guarded: the folder must be the
// user's own (or root's) and writable by nobody else, Koan must not run as
// root, and every window says the switch is on
// (.agents/notes/decisions/2026-12-05-shell-dev-switch-every-build.md).
inline constexpr char kShellSourceSwitch[] = "koan-shell-source";

// Installs the filter on `source` if the switch is set. `web_contents` is the
// shell page's, whose window badge shows how this load went. `resources` are
// the resource tables already added to `source`: their files come from the
// folder when it has them and from the binary otherwise. Other .js files (new
// shell modules) come only from the folder. Each call is one load of the shell
// page (koan_shell_source_check.h, ShellSourceLoad): each request checks the
// folder and the file first; a refusal serves the binary's shell for the rest
// of that load, and the next load (a reload) checks the folder afresh.
void MaybeServeShellFromFolder(
    content::WebContents* web_contents,
    content::WebUIDataSource* source,
    std::initializer_list<base::span<const webui::ResourcePath>> resources);

// What the switch is doing in one shell window. UI thread.
struct ShellSourceState {
  ShellSourceState();
  ShellSourceState(const ShellSourceState&);
  ShellSourceState& operator=(const ShellSourceState&);
  ~ShellSourceState();

  // The folder as given.
  base::FilePath folder;
  // Why the folder was refused for the shell loaded in this window; nullopt
  // while the folder is served.
  std::optional<std::string> refusal;
  // True when the refusal happened after at least one file of this load was
  // already served from the folder (so this window has a mixed shell until
  // reloaded).
  bool refused_mid_load = false;
};

// The state of the shell loaded in `web_contents` (a shell page), or nullopt
// when the switch is off. UI thread.
std::optional<ShellSourceState> GetShellSourceState(
    content::WebContents* web_contents);

// Runs `callback` when the state of `web_contents`'s shell changes (a new load
// starts, or this load is refused). UI thread.
base::CallbackListSubscription AddShellSourceStateCallback(
    content::WebContents* web_contents,
    base::RepeatingClosure callback);

// If the switch is on, puts a badge on `window` (a shell window's widget, whose
// shell page is `web_contents`) that says the shell comes from a folder, or why
// this load refused it. It is a native child widget over the window's corner,
// not part of the shell page, so the folder's own code cannot hide or remove
// it; it takes no pointer events. It lives as long as `window`. Called from
// WebUIBrowserWindow's constructor, on purpose: every shell window is one, so
// a shell page hosted in another kind of window would get no badge.
void MaybeShowShellSourceBadge(views::Widget* window,
                               content::WebContents* web_contents);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SHELL_SOURCE_H_
