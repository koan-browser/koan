// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_COMPONENTS_SESSIONS_KOAN_SESSION_RECOVERY_H_
#define KOAN_COMPONENTS_SESSIONS_KOAN_SESSION_RECOVERY_H_

#include <stddef.h>

#include <memory>
#include <optional>
#include <vector>

#include "base/functional/function_ref.h"
#include "components/sessions/core/command_storage_manager.h"
#include "components/sessions/core/sessions_export.h"

namespace base {
class FilePath;
}  // namespace base

namespace sessions {
class SessionCommand;
}  // namespace sessions

// Which session file to restore when some are damaged (#676). Built into
// //components/sessions (its BUILD.gn patch) and called from
// CommandStorageBackend::FindLastSessionFile() (command_storage_backend.cc's
// patch).
//
// Chromium restores the newest file that has its marker (written after a
// rebuild wrote the whole state) and reads it up to its first damaged
// command. It skips a newer file without the marker: a rebuild cut short by a
// crash, but also a file damaged before its marker (cut short, garbled). And
// when no file has the marker, it restores nothing and deletes them all, so
// every tab is lost without a word.
namespace koan {

// Reads a session file's commands, up to its first damaged one.
using ReadSessionFile =
    base::FunctionRef<std::vector<std::unique_ptr<sessions::SessionCommand>>(
        const base::FilePath&)>;

// `files` are the files FindLastSessionFile() looked at, newest first: none
// has the marker, but the last one if `last_has_marker`. Returns the index of
// the one that restores the most tabs (of a kTabRestore session, recently
// closed tabs: the most commands). On a tie the marked one, since a rebuild
// cut short holds part of the same state, else the newer one. Without
// unmarked files (every normal start) that is the marked one, and nothing
// is read. nullopt when no file has the marker and none restores anything.
SESSIONS_EXPORT std::optional<size_t> PickSessionFile(
    sessions::CommandStorageManager::SessionType type,
    const std::vector<base::FilePath>& files,
    bool last_has_marker,
    ReadSessionFile read);

}  // namespace koan

#endif  // KOAN_COMPONENTS_SESSIONS_KOAN_SESSION_RECOVERY_H_
