// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#ifndef KOAN_BROWSER_KOAN_SHELL_SOURCE_H_
#define KOAN_BROWSER_KOAN_SHELL_SOURCE_H_

#include <initializer_list>

#include "base/containers/span.h"
#include "ui/base/webui/resource_path.h"

namespace content {
class WebUIDataSource;
}

namespace koan {

// Starting Koan with --koan-shell-source=<folder> serves the shell's files
// (chrome://webui-browser) from that folder instead of from the binary, so a
// shell change needs a reload, not a build. A file the folder doesn't have
// (generated Mojo bindings, strings) still comes from the binary. Off unless
// the switch is given; every build has it
// (.agents/notes/decisions/2026-12-05-shell-dev-switch-every-build.md).
inline constexpr char kShellSourceSwitch[] = "koan-shell-source";

// Installs the filter on `source` if the switch is set. `resources` are the
// resource tables already added to `source`: their files come from the folder
// when it has them and from the binary otherwise. Other .js files (new shell
// modules) come only from the folder.
void MaybeServeShellFromFolder(
    content::WebUIDataSource* source,
    std::initializer_list<base::span<const webui::ResourcePath>> resources);

}  // namespace koan

#endif  // KOAN_BROWSER_KOAN_SHELL_SOURCE_H_
