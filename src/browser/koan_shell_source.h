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
class WebUIDataSource;
}

namespace views {
class Widget;
}

namespace koan {

// Starting Koan with --koan-shell-source=<folder> serves the shell's files
// (chrome://webui-browser) from that folder instead of from the binary, so a
// shell change needs a reload, not a build. A file the folder doesn't have
// (generated Mojo bindings, strings) still comes from the binary. Off unless
// the switch is given; every build has it, guarded: the folder must be the
// user's own and writable by nobody else, Koan must not run as root, and
// every window says the switch is on
// (.agents/notes/decisions/2026-12-05-shell-dev-switch-every-build.md).
inline constexpr char kShellSourceSwitch[] = "koan-shell-source";

// Installs the filter on `source` if the switch is set. `resources` are the
// resource tables already added to `source`: their files come from the folder
// when it has them and from the binary otherwise. Other .js files (new shell
// modules) come only from the folder. Each request checks the folder and the
// file first (koan_shell_source_check.h); the first refusal makes the rest of
// the run serve the binary's shell, and every window's badge says why.
void MaybeServeShellFromFolder(
    content::WebUIDataSource* source,
    std::initializer_list<base::span<const webui::ResourcePath>> resources);

// What the switch is doing in this process. UI thread.
struct ShellSourceState {
  ShellSourceState();
  ShellSourceState(const ShellSourceState&);
  ShellSourceState& operator=(const ShellSourceState&);
  ~ShellSourceState();

  // The folder as given.
  base::FilePath folder;
  // Why the folder was refused, so the built-in shell is served; nullopt
  // while the folder is served.
  std::optional<std::string> refusal;
};

// The state, or nullopt when the switch is off. UI thread.
std::optional<ShellSourceState> GetShellSourceState();

// Runs `callback` when the state changes (a refusal). UI thread.
base::CallbackListSubscription AddShellSourceStateCallback(
    base::RepeatingClosure callback);

// If the switch is on, puts a badge on `window` (a shell window's widget)
// that says the shell comes from a folder, or why the folder was refused. It
// is a native child widget over the window's corner, not part of the shell
// page, so the folder's own code cannot hide or remove it. It lives as long
// as `window`. Called from WebUIBrowserWindow's constructor.
void MaybeShowShellSourceBadge(views::Widget* window);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SHELL_SOURCE_H_
