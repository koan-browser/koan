// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/containers/koan_extension_events.h"

#include <algorithm>
#include <list>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/values.h"
#include "components/download/public/common/download_item.h"
#include "components/sessions/core/tab_restore_types.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/download_item_utils.h"
#include "content/public/browser/download_manager.h"
#include "content/public/browser/storage_partition_config.h"
#include "extensions/browser/event_router.h"
#include "extensions/common/extension.h"
#include "koan/browser/containers/koan_container_extensions.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/koan_features.h"

namespace koan::containers {

namespace {

constinit thread_local const ScopedEventSkip* g_event_skip = nullptr;

bool WillDispatchUnlessSkipped(
    const std::set<std::string>& off,
    const ScopedEventSkip::Filter& filter,
    const extensions::Event::WillDispatchCallback& next,
    content::BrowserContext* context,
    extensions::mojom::ContextType target_context,
    const extensions::Extension* extension,
    const base::DictValue* listener_filter,
    std::optional<base::ListValue>& event_args_out,
    extensions::mojom::EventFilteringInfoPtr& event_filtering_info_out,
    bool* dispatch_separate_event_out) {
  if (extension) {
    if (off.contains(extension->id())) {
      return false;
    }
    if (!filter.is_null() &&
        !filter.Run(context, extension->id(), event_args_out)) {
      return false;
    }
  }
  return next.is_null() ||
         next.Run(context, target_context, extension, listener_filter,
                  event_args_out, event_filtering_info_out,
                  dispatch_separate_event_out);
}

bool SkipEveryExtension(content::BrowserContext* context,
                        std::string_view extension_id,
                        std::optional<base::ListValue>& args_out) {
  return false;
}

// What an event about `tab` asks every extension that isn't off in its
// Space profile: nothing, unless it is an agent's tab without its profile's
// extensions, whose events none of them gets (#798; the tabs API's other
// events ask koan::HidesTabFromExtensionsOf()).
ScopedEventSkip::Filter FilterFor(content::WebContents* tab) {
  return HasAgentProcessesWithoutExtensions(tab)
             ? base::BindRepeating(&SkipEveryExtension)
             : ScopedEventSkip::Filter();
}

void Skip(extensions::Event& event,
          std::set<std::string> off,
          ScopedEventSkip::Filter filter) {
  if (off.empty() && filter.is_null()) {
    return;
  }
  event.will_dispatch_callback = base::BindRepeating(
      &WillDispatchUnlessSkipped, std::move(off), std::move(filter),
      std::move(event.will_dispatch_callback));
}

// The tabs of a recently closed entry, or the entry itself for a tab.
std::vector<const sessions::tab_restore::Tab*> TabsOf(
    const sessions::tab_restore::Entry& entry) {
  std::vector<const sessions::tab_restore::Tab*> tabs;
  const auto add = [&tabs](const auto& list) {
    for (const auto& tab : list) {
      tabs.push_back(tab.get());
    }
  };
  switch (entry.type) {
    case sessions::tab_restore::Type::TAB:
      tabs.push_back(static_cast<const sessions::tab_restore::Tab*>(&entry));
      break;
    case sessions::tab_restore::Type::WINDOW:
      add(static_cast<const sessions::tab_restore::Window&>(entry).tabs);
      break;
    case sessions::tab_restore::Type::GROUP:
      add(static_cast<const sessions::tab_restore::Group&>(entry).tabs);
      break;
    case sessions::tab_restore::Type::SPLIT:
      add(static_cast<const sessions::tab_restore::Split&>(entry).tabs);
      break;
  }
  return tabs;
}

}  // namespace

void SkipExtensionsOffIn(extensions::Event& event,
                         content::WebContents* contents) {
  Skip(event, ExtensionsOffInContents(contents), FilterFor(contents));
}

ScopedEventSkip::ScopedEventSkip() : reset_(&g_event_skip, this) {}

ScopedEventSkip::ScopedEventSkip(content::WebContents* tab)
    : off_(ExtensionsOffInContents(tab)),
      filter_(FilterFor(tab)),
      reset_(&g_event_skip, this) {}

ScopedEventSkip::ScopedEventSkip(std::set<std::string> off)
    : off_(std::move(off)), reset_(&g_event_skip, this) {}

ScopedEventSkip::ScopedEventSkip(Filter filter)
    : filter_(std::move(filter)), reset_(&g_event_skip, this) {}

ScopedEventSkip::~ScopedEventSkip() = default;

void ScopedEventSkip::Add(content::WebContents* tab) {
  off_.merge(ExtensionsOffInContents(tab));
  if (HasAgentProcessesWithoutExtensions(tab)) {
    filter_ = FilterFor(tab);
  }
}

void SkipExtensionsInScope(extensions::Event& event) {
  if (g_event_skip) {
    Skip(event, g_event_skip->off(), g_event_skip->filter());
  }
}

std::set<std::string> ExtensionsOffInDownload(
    const download::DownloadItem* download) {
  if (!download) {
    return {};
  }
  std::set<std::string> off;
  content::BrowserContext* context =
      content::DownloadItemUtils::GetBrowserContext(download);
  const std::string& data = download->GetSerializedEmbedderDownloadData();
  content::DownloadManager* manager =
      context ? context->GetDownloadManager() : nullptr;
  if (manager && !data.empty()) {
    // The partition the download was started in, also after a restart (the
    // downloads database keeps it).
    off = ExtensionsOffInPartition(
        context,
        manager->SerializedEmbedderDownloadDataToStoragePartitionConfig(data));
  }
  // And the tab that started it, while it is open.
  off.merge(ExtensionsOffInContents(
      content::DownloadItemUtils::GetOriginalWebContents(download)));
  return off;
}

bool IsCallingExtensionOffInDownload(const download::DownloadItem& download) {
  const std::string_view caller = CallingExtensionId();
  if (caller.empty()) {
    return false;
  }
  // Asked for every download a search goes through: nothing to parse for an
  // extension that is off nowhere.
  content::BrowserContext* context =
      content::DownloadItemUtils::GetBrowserContext(&download);
  if (!context || ProfilesExtensionIsOffIn(context, caller).empty()) {
    return false;
  }
  return ExtensionsOffInDownload(&download).contains(std::string(caller));
}

bool HidesClosedEntry(content::BrowserContext* context,
                      std::string_view extension_id,
                      const sessions::tab_restore::Entry& entry) {
  const std::vector<const sessions::tab_restore::Tab*> tabs = TabsOf(entry);
  // Real profiles (#754): another profile's closed tab, for an extension (a
  // WebUI page sees every tab).
  const bool by_profile =
      !extension_id.empty() && features::IsRealProfilesEnabled();
  const bool by_container =
      !ProfilesExtensionIsOffIn(context, extension_id).empty();
  if (tabs.empty() || (!by_profile && !by_container)) {
    return false;
  }
  for (const sessions::tab_restore::Tab* tab : tabs) {
    if (!(by_container && IsExtensionOffInSessionData(context, tab->extra_data,
                                                      extension_id)) &&
        !(by_profile && IsOtherProfilesClosedTab(context, tab->extra_data))) {
      return false;
    }
  }
  return true;
}

bool HidesClosedId(
    content::BrowserContext* context,
    std::string_view extension_id,
    const std::list<std::unique_ptr<sessions::tab_restore::Entry>>& entries,
    int id) {
  for (const auto& entry : entries) {
    if (entry->id.id() == id) {
      // Real profiles (#796): restoring a window or group would also bring
      // back the tabs of it that are another profile's.
      if (!extension_id.empty() && features::IsRealProfilesEnabled() &&
          std::ranges::any_of(
              TabsOf(*entry), [&](const sessions::tab_restore::Tab* tab) {
                return IsOtherProfilesClosedTab(context, tab->extra_data);
              })) {
        return true;
      }
      return HidesClosedEntry(context, extension_id, *entry);
    }
    if (entry->type == sessions::tab_restore::Type::TAB) {
      continue;
    }
    for (const sessions::tab_restore::Tab* tab : TabsOf(*entry)) {
      if (tab->id.id() == id) {
        return HidesClosedEntry(context, extension_id, *tab);
      }
    }
  }
  return false;
}

std::optional<int> MostRecentClosedIdFor(
    content::BrowserContext* context,
    std::string_view extension_id,
    const std::list<std::unique_ptr<sessions::tab_restore::Entry>>& entries) {
  if (extension_id.empty() || !features::IsRealProfilesEnabled()) {
    return std::nullopt;
  }
  for (const auto& entry : entries) {
    if (!HidesClosedId(context, extension_id, entries, entry->id.id())) {
      return entry->id.id();
    }
    // A window or group with some of its tabs: the most recent of those (a
    // window's in its order, as sessions.getRecentlyClosed lists them).
    if (entry->type == sessions::tab_restore::Type::TAB) {
      continue;
    }
    for (const sessions::tab_restore::Tab* tab : TabsOf(*entry)) {
      if (!HidesClosedEntry(context, extension_id, *tab)) {
        return tab->id.id();
      }
    }
  }
  return std::nullopt;
}

}  // namespace koan::containers
