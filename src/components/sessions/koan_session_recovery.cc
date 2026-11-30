// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/components/sessions/koan_session_recovery.h"

#include <set>
#include <string>

#include "base/files/file_path.h"
#include "base/logging.h"
#include "components/sessions/core/session_command.h"
#include "components/sessions/core/session_id.h"
#include "components/sessions/core/session_service_commands.h"
#include "components/sessions/core/session_types.h"

namespace koan {

namespace {

using SessionType = sessions::CommandStorageManager::SessionType;

// How much `commands` restore: tabs in windows, as a restore would rebuild
// them (it drops tabs without a page and windows without tabs, and stops at
// a command it can't parse).
size_t Restores(
    SessionType type,
    const std::vector<std::unique_ptr<sessions::SessionCommand>>& commands) {
  if (type == SessionType::kTabRestore) {
    return commands.size();
  }
  std::vector<std::unique_ptr<sessions::SessionWindow>> windows;
  SessionID active_window_id = SessionID::InvalidValue();
  std::string platform_session_id;
  std::set<SessionID> discarded_window_ids;
  sessions::RestoreSessionFromCommands(commands, &windows, &active_window_id,
                                       &platform_session_id,
                                       &discarded_window_ids);
  size_t tabs = 0;
  for (const std::unique_ptr<sessions::SessionWindow>& window : windows) {
    tabs += window->tabs.size();
  }
  return tabs;
}

}  // namespace

std::optional<size_t> PickSessionFile(SessionType type,
                                      const std::vector<base::FilePath>& files,
                                      bool last_has_marker,
                                      ReadSessionFile read) {
  if (files.empty()) {
    return std::nullopt;
  }
  if (last_has_marker && files.size() == 1) {
    return 0;
  }
  std::optional<size_t> best;
  size_t best_count = 0;
  for (size_t i = 0; i < files.size(); ++i) {
    const bool marked = last_has_marker && i + 1 == files.size();
    const size_t count = Restores(type, read(files[i]));
    if (count > best_count || (marked && count == best_count)) {
      best = i;
      best_count = count;
    }
  }
  if (best && !(last_has_marker && *best + 1 == files.size())) {
    LOG(WARNING) << "Koan: the session file with the marker is damaged or "
                    "missing; restoring "
                 << files[*best].BaseName() << " instead (" << best_count
                 << (type == SessionType::kTabRestore ? " commands)"
                                                      : " tabs)");
  }
  return best;
}

}  // namespace koan
