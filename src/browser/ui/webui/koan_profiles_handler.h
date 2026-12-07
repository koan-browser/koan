// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_WEBUI_KOAN_PROFILES_HANDLER_H_
#define KOAN_BROWSER_UI_WEBUI_KOAN_PROFILES_HANDLER_H_

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/containers/flat_map.h"
#include "base/memory/raw_ref.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile_manager_observer.h"
#include "components/prefs/pref_change_registrar.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_registry_observer.h"
#include "koan/browser/ui/views/koan_space_tunnels.h"
#include "ui/shell_dialogs/select_file_dialog.h"

class Profile;
class ProfileManager;

namespace koan {

// Settings > Tab Management > Profiles (#477, koan_space_profiles.h).
// Messages from the page:
//   koanGetProfiles()                -> Profiles()
//   koanGetProfileSizes()            -> {id: bytes on disk}
//   koanRenameProfile(id, name)      -> bool
//   koanSetProfileColor(id, color)   -> bool
//   koanClearProfileData(id)         -> bool, once cleared
//   koanDeleteProfile(id)            -> bool, once its data is gone
//   koanShowProfileExtensions(id)    -> bool: the Space menu's Extensions...
//                                       for a Space that uses it
//   koanCreateProfile(name)          -> the new profile's id, or null (with
//                                       kKoanRealProfiles only, #749)
// With kKoanRealProfiles, each profile's own settings (#759; Default's as
// "Default", koan_space_profiles.h):
//   koanSetProfileSearchEngine(id, engine) -> bool
//   koanChooseProfileDownloadFolder(id)    -> bool, once a folder is picked
//                                             (false: cancelled)
//   koanShowProfilePage(id, page)    -> bool: 'extensions', 'passwords' or
//                                       'autofill', a tab of the profile
//   koanMoveSpaceToProfile(space, id) -> bool: a Space that uses a profile
//                                       to be deleted moves first (Arc's
//                                       rule; asks as Set Profile does)
//   koanSetProfileProxy(id, kind, text) -> bool: its proxy (#795): kind
//                                       'direct', 'server' (text: the
//                                       server) or 'ssh' (text: the host);
//                                       false for one that is refused
//   koanReconnectProfileProxy(id)    -> bool: Reconnect for its SSH tunnel
// and the event "koan-profiles-changed" (Profiles()) when a profile is made,
// renamed, recoloured, deleted, or given another proxy or extension list
// anywhere (the Create-a-Space form, a Space's menu, another settings tab),
// when an extension is installed, removed or updated (the names of the
// ones that are off), and with real profiles when a Space or a profile's
// search engines or downloads folder change, or a profile's SSH tunnel
// does.
class KoanProfilesHandler : public content::WebUIMessageHandler,
                            public extensions::ExtensionRegistryObserver,
                            public ProfileManagerObserver,
                            public KoanSpaceTunnels::Observer,
                            public ui::SelectFileDialog::Listener {
 public:
  // `profile`: the regular profile whose profiles are shown.
  explicit KoanProfilesHandler(Profile& profile);
  KoanProfilesHandler(const KoanProfilesHandler&) = delete;
  KoanProfilesHandler& operator=(const KoanProfilesHandler&) = delete;
  ~KoanProfilesHandler() override;

  // content::WebUIMessageHandler:
  void RegisterMessages() override;
  void OnJavascriptAllowed() override;
  void OnJavascriptDisallowed() override;

  // extensions::ExtensionRegistryObserver:
  void OnExtensionInstalled(content::BrowserContext* browser_context,
                            const extensions::Extension* extension,
                            bool is_update) override;
  void OnExtensionUninstalled(content::BrowserContext* browser_context,
                              const extensions::Extension* extension,
                              extensions::UninstallReason reason) override;

  // ProfileManagerObserver: a profile just made has loaded (its settings
  // can be shown), with real profiles.
  void OnProfileAdded(Profile* profile) override;
  void OnProfileManagerDestroying() override;

  // KoanSpaceTunnels::Observer:
  void OnSpaceTunnelsChanged() override;

  // ui::SelectFileDialog::Listener:
  void FileSelected(const ui::SelectedFileInfo& file, int index) override;
  void FileSelectionCanceled() override;

 private:
  class EnginesWatcher;
  class DownloadsWatcher;

  void HandleGet(const base::ListValue& args);
  void HandleGetSizes(const base::ListValue& args);
  void HandleRename(const base::ListValue& args);
  void HandleSetColor(const base::ListValue& args);
  void HandleClearData(const base::ListValue& args);
  void HandleDelete(const base::ListValue& args);
  void HandleShowExtensions(const base::ListValue& args);
  void HandleCreate(const base::ListValue& args);
  void HandleSetSearchEngine(const base::ListValue& args);
  void HandleChooseDownloadFolder(const base::ListValue& args);
  void HandleShowPage(const base::ListValue& args);
  void HandleMoveSpace(const base::ListValue& args);
  void HandleSetProxy(const base::ListValue& args);
  void HandleReconnectProxy(const base::ListValue& args);

  void OnSizes(base::Value callback_id,
               base::flat_map<std::string, int64_t> sizes);
  void Resolve(base::Value callback_id, bool ok);
  void OnProfilesChanged();
  // OnProfilesChanged() in a task, once for several changes: from the
  // watchers below, which Profiles() makes anew.
  void ScheduleProfilesChanged();
  // With real profiles: watches what Profiles() showed (each window's
  // Spaces, each profile's search engines and downloads folder).
  void WatchShownProfiles();
  // A window's Spaces changed: ScheduleProfilesChanged() if a Space was
  // made, renamed, removed or given another profile (not for a Space
  // switch).
  void OnSpacesChanged();
  // Each Space of every window with Spaces, as "<id> <profile> <name>".
  std::vector<std::string> SpacesKey();

  // {profiles: [{id, name, color, real, spaces: [name], openTabs,
  //               essentials, pinnedTabs, proxy: {server, ssh, state,
  //               disconnected} or null, extensionsOff: [{id, name,
  //               icon}]}],
  //  colors: [{color, name, css}],
  //  real: kKoanRealProfiles is on (#749): the profiles are real ones,
  //        and New Profile is in Settings,
  //  and with it, each profile's spaceIds (SpaceProfileInfo::space_ids) and
  //  settings: {searchEngines: [{id, name}], searchEngine,
  //  searchEngineManaged, downloadFolder, downloadFolderManaged}, and
  //  Default's: defaultProfile: {id, name, settings}}
  base::DictValue Profiles();

  const raw_ref<Profile> profile_;
  PrefChangeRegistrar pref_change_registrar_;
  // Koan's real profiles (#749), in local state.
  PrefChangeRegistrar local_state_registrar_;
  base::ScopedObservation<extensions::ExtensionRegistry,
                          extensions::ExtensionRegistryObserver>
      extension_registry_observation_{this};
  base::ScopedObservation<ProfileManager, ProfileManagerObserver>
      profile_manager_observation_{this};
  base::ScopedObservation<KoanSpaceTunnels, KoanSpaceTunnels::Observer>
      tunnels_observation_{this};
  std::vector<base::CallbackListSubscription> spaces_subscriptions_;
  std::vector<std::string> shown_spaces_;
  std::vector<std::unique_ptr<EnginesWatcher>> engines_watchers_;
  std::vector<std::unique_ptr<DownloadsWatcher>> downloads_watchers_;
  bool profiles_changed_scheduled_ = false;
  // Change... of a profile's downloads folder: the dialog, and for which
  // profile and reply.
  scoped_refptr<ui::SelectFileDialog> select_folder_dialog_;
  std::string select_folder_profile_;
  base::Value select_folder_callback_;
  base::WeakPtrFactory<KoanProfilesHandler> weak_factory_{this};
};

}  // namespace koan

#endif  // KOAN_BROWSER_UI_WEBUI_KOAN_PROFILES_HANDLER_H_
