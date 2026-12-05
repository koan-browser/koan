// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_session_data.h"

#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/unguessable_token.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/session_storage_namespace_handle.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "koan/browser/containers/koan_containers.h"
#include "koan/browser/koan_switches.h"
#include "koan/browser/profiles/koan_profile_migration.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_folders.h"
#include "koan/browser/ui/views/koan_pinned_tabs.h"
#include "koan/browser/ui/views/koan_spaces.h"

namespace koan {

// The migration rewrites these keys of a restored tab (#757).
static_assert(std::string_view(real_profiles::migration::kTabContainerKey) ==
              containers::kContainerSessionKey);
static_assert(std::string_view(real_profiles::migration::kTabProfileKey) ==
              kTabProfileSessionKey);

namespace {

// Keys of Koan's data in a tab's session extra data.
constexpr std::string_view kKeyPrefix = "koan.";

// The TabRestoreHook for kTabProfileSessionKey: a tab of a Koan profile that
// ProfileOfRestoredTab() couldn't put back in it (the profile is gone) never
// loads its pages in the window's profile.
void OnRestoringProfileTab(
    content::WebContents* contents,
    const std::string& data,
    bool from_session_restore,
    std::vector<std::unique_ptr<content::NavigationEntry>>& entries,
    int& selected_navigation) {
  if (!real_profiles::IsEnabled() ||
      real_profiles::DirOf(
          Profile::FromBrowserContext(contents->GetBrowserContext())) == data) {
    return;
  }
  containers::BlankRestoredTab(contents, entries, selected_navigation);
}

// The features that act on a tab or window while it is restored.
constexpr TabRestoreHook kTabRestoreHooks[] = {
    {kPinnedTabSessionKey, &OnRestoringPinnedTab},
    {containers::kContainerSessionKey, &containers::OnRestoringContainerTab},
    // Last: its blank page is final.
    {kTabProfileSessionKey, &OnRestoringProfileTab},
};
constexpr WindowRestoreHook kWindowRestoreHooks[] = {
    {kFolderSessionKey, &OnRestoringFolders},
    {kShownSpaceSessionKey, &OnRestoringShownSpace},
};

// `contents`' Koan profile (real_profiles::DirOf()), or empty for the host's
// tabs, an off-the-record tab and any tab with the flag off.
std::string TabProfileOf(content::WebContents* contents) {
  Profile* profile = Profile::FromBrowserContext(contents->GetBrowserContext());
  return real_profiles::IsEnabled() && !profile->IsOffTheRecord()
             ? real_profiles::DirOf(profile)
             : std::string();
}

// Koan's entries of a restored tab's or window's extra data.
std::map<std::string, std::string> KoanEntries(
    const std::map<std::string, std::string>& extra_data) {
  std::map<std::string, std::string> koan_data;
  for (const auto& [key, data] : extra_data) {
    if (base::StartsWith(key, kKeyPrefix) && !data.empty()) {
      koan_data[key] = data;
    }
  }
  return koan_data;
}

// The window's store, or null for a window without Koan's UI.
std::map<std::string, std::string>* WindowStore(
    const BrowserWindowInterface* browser) {
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  KoanBrowserViewController* controller =
      browser_view ? KoanBrowserViewController::From(browser_view) : nullptr;
  return controller ? &controller->session_data() : nullptr;
}

// Writes one entry of `contents`' data to the session (empty: removes it).
void WriteToSession(content::WebContents* contents,
                    const std::string& key,
                    const std::string& data) {
  // The window's session: a tab of a Koan profile is the host's.
  SessionService* session =
      SessionServiceFactory::GetForProfile(SessionProfileOfTab(contents));
  const SessionID window_id =
      sessions::SessionTabHelper::IdForWindowContainingTab(contents);
  const SessionID tab_id = sessions::SessionTabHelper::IdForTab(contents);
  // Not in a window yet: the session file gets it when the window's
  // commands are built.
  if (!session || !window_id.is_valid() || !tab_id.is_valid()) {
    return;
  }
  session->AddTabExtraData(window_id, tab_id, key.c_str(), data);
}

// The data of one tab. Moves to the new WebContents when a discard replaces
// the tab's.
class KoanTabSessionData
    : public content::WebContentsUserData<KoanTabSessionData>,
      public content::WebContentsObserver {
 public:
  ~KoanTabSessionData() override = default;

  std::map<std::string, std::string>& data() { return data_; }

  // content::WebContentsObserver:
  void AboutToBeDiscarded(content::WebContents* new_contents) override {
    KoanTabSessionData::CreateForWebContents(new_contents);
    KoanTabSessionData::FromWebContents(new_contents)->data_ = data_;
    // Saved under the new tab's id once it is in its window.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<content::WebContents> contents) {
                         if (!contents) {
                           return;
                         }
                         for (const auto& [key, data] :
                              GetTabSessionData(contents.get())) {
                           WriteToSession(contents.get(), key, data);
                         }
                       },
                       new_contents->GetWeakPtr()));
  }

 private:
  friend WebContentsUserData;
  explicit KoanTabSessionData(content::WebContents* contents)
      : WebContentsUserData(*contents), WebContentsObserver(contents) {}

  std::map<std::string, std::string> data_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(KoanTabSessionData);

}  // namespace

std::string GetTabSessionData(content::WebContents* contents,
                              std::string_view key) {
  KoanTabSessionData* store =
      contents ? KoanTabSessionData::FromWebContents(contents) : nullptr;
  if (!store) {
    return std::string();
  }
  auto it = store->data().find(std::string(key));
  return it == store->data().end() ? std::string() : it->second;
}

void SetTabSessionData(content::WebContents* contents,
                       std::string_view key,
                       std::string data) {
  CHECK(base::StartsWith(key, kKeyPrefix));
  KoanTabSessionData::CreateForWebContents(contents);
  std::map<std::string, std::string>& store =
      KoanTabSessionData::FromWebContents(contents)->data();
  const std::string name(key);
  if (data.empty()) {
    store.erase(name);
  } else {
    store[name] = data;
  }
  WriteToSession(contents, name, data);
}

std::map<std::string, std::string> GetTabSessionData(
    content::WebContents* contents) {
  KoanTabSessionData* store =
      contents ? KoanTabSessionData::FromWebContents(contents) : nullptr;
  std::map<std::string, std::string> data =
      store ? store->data() : std::map<std::string, std::string>();
  // The tab's profile as it is now, whether or not RecordTabProfile() ran.
  if (contents) {
    if (const std::string dir = TabProfileOf(contents); dir.empty()) {
      data.erase(kTabProfileSessionKey);
    } else {
      data[kTabProfileSessionKey] = dir;
    }
  }
  return data;
}

Profile* SessionProfileOfTab(content::WebContents* contents) {
  Profile* profile = Profile::FromBrowserContext(contents->GetBrowserContext());
  if (!real_profiles::IsEnabled()) {
    return profile;
  }
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(contents);
  BrowserWindowInterface* window =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  return window ? window->GetProfile() : profile;
}

Profile* ProfileOfRestoredTab(
    Profile* window_profile,
    const std::map<std::string, std::string>& extra_data,
    content::SessionStorageNamespaceHandle** session_storage) {
  if (!real_profiles::IsEnabled() || window_profile->IsOffTheRecord()) {
    return window_profile;
  }
  // Its profile, or the one its container became (#757).
  const std::string dir = real_profiles::migration::ProfileOfTabData(
      extra_data, real_profiles::MigratedContainerProfiles());
  if (dir.empty()) {
    return window_profile;
  }
  if (Profile* profile = real_profiles::GetLoadedProfile(dir)) {
    return profile;
  }
  // Gone: OnRestoringProfileTab() blanks the tab.
  if (session_storage) {
    *session_storage = nullptr;
  }
  return window_profile;
}

void RecordTabProfile(content::WebContents* contents) {
  const std::string dir = TabProfileOf(contents);
  if (GetTabSessionData(contents, kTabProfileSessionKey) != dir) {
    SetTabSessionData(contents, kTabProfileSessionKey, dir);
  }
}

void DeleteStaleProfileSessionData() {
  if (!real_profiles::IsEnabled()) {
    return;
  }
  for (const real_profiles::KoanProfile& listed :
       real_profiles::GetProfiles()) {
    if (Profile* profile = real_profiles::GetLoadedProfile(listed.dir)) {
      profile->GetDefaultStoragePartition()->DeleteStaleSessionData();
    }
  }
}

void OnRestoringTab(
    content::WebContents* contents,
    const std::map<std::string, std::string>& extra_data,
    bool from_session_restore,
    std::vector<std::unique_ptr<content::NavigationEntry>>& entries,
    int& selected_navigation) {
  std::map<std::string, std::string> koan_data = KoanEntries(extra_data);
  if (koan_data.empty()) {
    return;
  }
  // A tab of a container that became a profile (#757) is that profile's,
  // in its Space's profile; ProfileOfRestoredTab() made it there.
  real_profiles::migration::MapTabData(
      koan_data, real_profiles::MigratedContainerProfiles());
  KoanTabSessionData::CreateForWebContents(contents);
  KoanTabSessionData::FromWebContents(contents)->data() = koan_data;
  for (const TabRestoreHook& hook : kTabRestoreHooks) {
    auto it = koan_data.find(hook.key);
    if (it != koan_data.end()) {
      hook.on_restoring(contents, it->second, from_session_restore, entries,
                        selected_navigation);
    }
  }
}

void SetUpTestWindowData(KoanBrowserViewController* controller) {
  if (!base::CommandLine::ForCurrentProcess()->HasSwitch(
          switches::kTestWindowData)) {
    return;
  }
  // After the window is set up: a restored or reopened window gets its data
  // right after it is created.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<KoanBrowserViewController> controller) {
            BrowserWindowInterface* browser =
                controller ? controller->browser_view()->browser() : nullptr;
            if (browser &&
                GetWindowSessionData(browser, kTestWindowDataKey).empty()) {
              SetWindowSessionData(browser, kTestWindowDataKey,
                                   base::UnguessableToken::Create().ToString());
            }
          },
          controller->GetWeakPtr()));
}

std::string GetWindowSessionData(const BrowserWindowInterface* browser,
                                 std::string_view key) {
  const std::map<std::string, std::string>* store = WindowStore(browser);
  if (!store) {
    return std::string();
  }
  auto it = store->find(std::string(key));
  return it == store->end() ? std::string() : it->second;
}

void SetWindowSessionData(BrowserWindowInterface* browser,
                          std::string_view key,
                          std::string data) {
  CHECK(base::StartsWith(key, kKeyPrefix));
  std::map<std::string, std::string>* store = WindowStore(browser);
  if (!store) {
    return;
  }
  const std::string name(key);
  if (data.empty()) {
    store->erase(name);
  } else {
    (*store)[name] = data;
  }
  if (SessionService* session =
          SessionServiceFactory::GetForProfile(browser->GetProfile())) {
    session->AddWindowExtraData(browser->GetSessionID(), name.c_str(), data);
  }
}

std::map<std::string, std::string> GetWindowSessionData(
    const BrowserWindowInterface* browser) {
  const std::map<std::string, std::string>* store = WindowStore(browser);
  return store ? *store : std::map<std::string, std::string>();
}

void OnRestoringWindow(BrowserWindowInterface* browser,
                       const std::map<std::string, std::string>& extra_data,
                       bool from_session_restore) {
  std::map<std::string, std::string> koan_data = KoanEntries(extra_data);
  std::map<std::string, std::string>* store = WindowStore(browser);
  if (koan_data.empty() || !store) {
    return;
  }
  // Merged: a session can be restored into a window that is already open
  // (e.g. "Restore" after a crash), and its own data stays. The restored
  // window has a new id, and the session file is only rebuilt now and then,
  // so its data is written again under that id (what SessionService does for
  // a restored tab's data, see BuildCommandsForTab()).
  SessionService* session =
      SessionServiceFactory::GetForProfile(browser->GetProfile());
  for (const auto& [key, data] : koan_data) {
    (*store)[key] = data;
    if (session) {
      session->AddWindowExtraData(browser->GetSessionID(), key.c_str(), data);
    }
  }
  for (const WindowRestoreHook& hook : kWindowRestoreHooks) {
    auto it = koan_data.find(hook.key);
    if (it != koan_data.end()) {
      hook.on_restoring(browser, it->second, from_session_restore);
    }
  }
}

}  // namespace koan
