// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/importer/koan_imported_tabs.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/logging.h"
#include "base/memory/scoped_refptr.h"
#include "base/task/sequenced_task_runner.h"
#include "components/sessions/core/command_storage_backend.h"
#include "components/sessions/core/command_storage_manager.h"
#include "components/sessions/core/session_command.h"
#include "components/sessions/core/session_constants.h"
#include "components/sessions/core/session_service_commands.h"
#include "components/sessions/core/session_types.h"
#include "components/tab_groups/tab_group_id.h"
#include "koan/browser/importer/koan_chromium_profile_reader.h"
#include "koan/browser/importer/koan_import_sources.h"
#include "koan/browser/importer/koan_imported_spaces.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace koan::importer {

namespace {

// More than any session file (upstream's hold a few windows' tabs, each with
// a few navigations around its current one).
constexpr size_t kMaxSessionFileSize = 64u << 20;

// The pages an open tab may be on, as a pinned tab's (Zen's import:
// kImportableSchemes).
bool IsImportableUrl(const GURL& url) {
  return url.is_valid() &&
         (url.SchemeIsHTTPOrHTTPS() || url.SchemeIs(url::kFtpScheme) ||
          url.SchemeIsFile());
}

// `tab` as a plan's tab, or nothing for a page Koan doesn't import.
std::optional<ImportedItem> TabItem(const sessions::SessionTab& tab) {
  if (tab.navigations.empty()) {
    return std::nullopt;
  }
  const int current = tab.normalized_navigation_index();
  const sessions::SerializedNavigationEntry& entry =
      tab.navigations[static_cast<size_t>(current)];
  if (!IsImportableUrl(entry.virtual_url())) {
    return std::nullopt;
  }
  ImportedItem item;
  item.url = entry.virtual_url();
  item.title = entry.title();
  item.navigations = tab.navigations;
  item.current_navigation = current;
  return item;
}

// The tabs of one window, in order: its pinned tabs (`pinned`), its groups
// as folders (`folders`, in the order their first tab comes) and its other
// tabs (`loose`). `selected` marks the window's selected tab.
struct WindowTabs {
  std::vector<ImportedItem> pinned;
  std::vector<ImportedItem> folders;
  std::vector<ImportedItem> loose;
};

WindowTabs TabsOf(const sessions::SessionWindow& window, bool keep_selected) {
  WindowTabs tabs;
  std::map<tab_groups::TabGroupId, size_t> folder_of;
  for (size_t i = 0; i < window.tabs.size(); ++i) {
    const sessions::SessionTab& tab = *window.tabs[i];
    std::optional<ImportedItem> item = TabItem(tab);
    if (!item) {
      continue;
    }
    item->selected =
        keep_selected && static_cast<int>(i) == window.selected_tab_index;
    if (tab.pinned) {
      tabs.pinned.push_back(std::move(*item));
      continue;
    }
    if (!tab.group) {
      tabs.loose.push_back(std::move(*item));
      continue;
    }
    auto [it, added] = folder_of.try_emplace(*tab.group, tabs.folders.size());
    if (added) {
      ImportedItem& folder = tabs.folders.emplace_back();
      folder.is_folder = true;
      const auto group = std::ranges::find_if(
          window.tab_groups,
          [&](const std::unique_ptr<sessions::SessionTabGroup>& session_group) {
            return session_group->id == *tab.group;
          });
      if (group != window.tab_groups.end()) {
        folder.title = (*group)->visual_data.title();
        folder.collapsed = (*group)->visual_data.is_collapsed();
      }
    }
    tabs.folders[it->second].children.push_back(std::move(*item));
  }
  return tabs;
}

// Copies the profile's session files (not its other files) into `to`'s
// Sessions folder; false if there are none.
bool CopySessionFiles(const base::FilePath& profile_dir,
                      const base::FilePath& to) {
  const base::FilePath sessions_dir = to.Append(sessions::kSessionsDirectory);
  if (!base::CreateDirectory(sessions_dir)) {
    return false;
  }
  bool copied = false;
  base::FileEnumerator files(
      profile_dir.Append(sessions::kSessionsDirectory), /*recursive=*/false,
      base::FileEnumerator::FILES,
      base::FilePath::StringType(sessions::kSessionFileNamePrefix) +
          FILE_PATH_LITERAL("_*"));
  for (base::FilePath file = files.Next(); !file.empty(); file = files.Next()) {
    std::string contents;
    // A regular file only: another browser's folder may hold anything.
    if (ReadRegularFile(file, kMaxSessionFileSize, contents) &&
        base::WriteFile(sessions_dir.Append(file.BaseName()), contents)) {
      copied = true;
    }
  }
  return copied;
}

}  // namespace

void AddOpenTabs(
    const std::vector<std::unique_ptr<sessions::SessionWindow>>& windows,
    SessionID active_window,
    ImportedSpace& space) {
  std::vector<const sessions::SessionWindow*> normal;
  for (const std::unique_ptr<sessions::SessionWindow>& window : windows) {
    if (window->type == sessions::SessionWindow::TYPE_NORMAL) {
      normal.push_back(window.get());
    }
  }
  // The active window first, the others in the session's order.
  std::ranges::stable_partition(normal, [&](const sessions::SessionWindow* w) {
    return w->window_id == active_window;
  });
  // The pinned tabs' pages so far: a browser that shows its pinned tabs in
  // every window (Helium) has them in each window's session; they come once.
  std::set<GURL> pinned_urls;
  std::vector<ImportedItem> pinned;
  std::vector<ImportedItem> folders;
  for (const sessions::SessionWindow* window : normal) {
    WindowTabs tabs =
        TabsOf(*window, /*keep_selected=*/window == normal.front());
    for (ImportedItem& item : tabs.pinned) {
      if (pinned_urls.insert(item.url).second) {
        pinned.push_back(std::move(item));
      }
    }
    std::ranges::move(tabs.folders, std::back_inserter(folders));
    std::ranges::move(tabs.loose, std::back_inserter(space.tabs));
  }
  std::ranges::move(pinned, std::back_inserter(space.items));
  std::ranges::move(folders, std::back_inserter(space.items));
}

namespace {

// Runs `visit` on every tab (not folder) of `items`, folders' too.
template <typename Items, typename Visit>
void ForEachTab(Items& items, const Visit& visit) {
  for (auto& item : items) {
    if (item.is_folder) {
      ForEachTab(item.children, visit);
    } else {
      visit(item);
    }
  }
}

}  // namespace

std::set<GURL> UntitledUrls(const ImportedSpace& space) {
  std::set<GURL> urls;
  const auto add = [&](const ImportedItem& item) {
    if (item.title.empty()) {
      urls.insert(item.url);
    }
    for (const sessions::SerializedNavigationEntry& entry : item.navigations) {
      if (entry.title().empty()) {
        urls.insert(entry.virtual_url());
      }
    }
  };
  ForEachTab(space.items, add);
  ForEachTab(space.tabs, add);
  return urls;
}

void FillMissingTitles(const std::map<GURL, std::u16string>& titles,
                       ImportedSpace& space) {
  if (titles.empty()) {
    return;
  }
  const auto title_of = [&](const GURL& url) {
    const auto it = titles.find(url);
    return it == titles.end() ? std::u16string() : it->second;
  };
  const auto fill = [&](ImportedItem& item) {
    for (sessions::SerializedNavigationEntry& entry : item.navigations) {
      if (entry.title().empty()) {
        entry.set_title(title_of(entry.virtual_url()));
      }
    }
    if (item.title.empty()) {
      item.title = title_of(item.url);
    }
  };
  ForEachTab(space.items, fill);
  ForEachTab(space.tabs, fill);
}

std::optional<ImportedSpace> ReadOpenTabs(const base::FilePath& profile_dir) {
  base::ScopedTempDir copy;
  if (!copy.CreateUniqueTempDir() ||
      !CopySessionFiles(profile_dir, copy.GetPath())) {
    if (base::DirectoryExists(
            profile_dir.Append(sessions::kEncryptedSessionsDirectory))) {
      LOG(WARNING) << "Koan import: the open tabs are only in encrypted "
                      "session files; not imported";
    }
    return std::nullopt;
  }
  // Upstream's reader: the newest session file with its marker (a complete
  // state), read on this thread. It deletes the folder's other session files,
  // which are the copies'.
  auto backend = base::MakeRefCounted<sessions::CommandStorageBackend>(
      base::SequencedTaskRunner::GetCurrentDefault(), copy.GetPath(),
      sessions::CommandStorageManager::SessionType::kSessionRestore,
      /*encryptor=*/nullptr);
  sessions::CommandStorageBackend::ReadCommandsResult read =
      backend->ReadLastSessionCommands();
  if (read.commands.empty()) {
    return std::nullopt;
  }
  std::vector<std::unique_ptr<sessions::SessionWindow>> windows;
  SessionID active_window = SessionID::InvalidValue();
  std::string platform_session_id;
  std::set<SessionID> discarded_windows;
  const sessions::SessionReplayResult result =
      sessions::RestoreSessionFromCommands(read.commands, &windows,
                                           &active_window, &platform_session_id,
                                           &discarded_windows);
  if (result == sessions::SessionReplayResult::kCorruptedCommand) {
    // Commands a newer browser wrote that this one doesn't know: the windows
    // read before them still come.
    LOG(WARNING) << "Koan import: the last session is only partly readable";
  }
  ImportedSpace space;
  AddOpenTabs(windows, active_window, space);
  // Titles the session missed, from the same profile's history (a copy),
  // looked up for those pages only.
  if (const std::set<GURL> untitled = UntitledUrls(space); !untitled.empty()) {
    FillMissingTitles(
        ReadHistoryTitles(profile_dir.Append(FILE_PATH_LITERAL("History")),
                          untitled),
        space);
  }
  return space;
}

}  // namespace koan::importer
