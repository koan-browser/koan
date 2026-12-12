// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_remote_profiles.h"

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/containers/flat_set.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/one_shot_event.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_manager_observer.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/common/chrome_switches.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/page_type.h"
#include "extensions/browser/api/proxy/proxy_pref_transformer.h"
#include "extensions/browser/extension_pref_value_map.h"
#include "extensions/browser/extension_pref_value_map_factory.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_prefs_helper.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_registry_observer.h"
#include "extensions/browser/extension_system.h"
#include "extensions/browser/pref_transformer_interface.h"
#include "extensions/common/extension.h"
#include "extensions/common/extension_id.h"
#include "extensions/common/extension_set.h"
#include "koan/browser/remote/koan_remote_extension_pref_store.h"
#include "koan/browser/remote/koan_remote_prefs.h"
#include "koan/browser/remote/koan_remote_profile_controller.h"
#include "koan/browser/remote/koan_remote_profile_shell.h"
#include "koan/browser/remote/koan_remote_shell.h"
#include "koan/browser/remote/koan_ssh_command.h"
#include "koan/browser/remote/koan_ssh_config.h"
#include "koan/browser/remote/koan_ssh_tunnel_platform_posix.h"

namespace koan {

namespace {

using remote::RemoteProfileController;

// Inside Koan's Flatpak (/.flatpak-info). Both checks below run once, with
// plain system calls (this is the UI thread), and are cached.
bool IsSandboxed() {
  return remote::IsInFlatpakSandbox();
}

// Whether Koan can run tunnels here: always outside the Flatpak; inside it
// only if the sandbox has the SSH agent socket (the manifest's
// --socket=ssh-auth, which an override can take away). Without it a remote
// profile holds DOWN, says SSH isn't available and why
// (RemoteShellValue()'s "sandboxed"), and no ssh runs.
bool TunnelsAvailable() {
  return !IsSandboxed() || remote::FlatpakAllowsSshAgent();
}

// Inside the Flatpak, Koan's own known_hosts, which ssh writes a key the user
// trusts to (the sandbox shows ~/.ssh/known_hosts read-only): one for all
// profiles, like the user's, in the user data folder (the app's own
// ~/.var/app/<id>/config/koan, or a --user-data-dir). Empty outside it.
base::FilePath SandboxKnownHostsFile(const Profile& profile) {
  return IsSandboxed()
             ? profile.GetPath().DirName().AppendASCII("KoanSsh").AppendASCII(
                   "known_hosts")
             : base::FilePath();
}

// Whether an extension may set the proxy or WebRTC policy of `context`: not
// in a remote profile or one of its off-the-record profiles (which read its
// proxy value). The rule itself is tested in :prefs.
bool ExtensionsMayChangeProxyPrefsIn(content::BrowserContext* context) {
  Profile* profile = context ? Profile::FromBrowserContext(context) : nullptr;
  return remote::ExtensionsMayChangeProxyPrefs(
      profile ? profile->GetOriginalProfile()->GetPrefs() : nullptr);
}

class RemoteProxyPrefTransformer : public extensions::ProxyPrefTransformer {
 public:
  // extensions::PrefTransformerInterface:
  bool IsExtensionModifiable(content::BrowserContext* context) const override {
    return ExtensionsMayChangeProxyPrefsIn(context) &&
           extensions::ProxyPrefTransformer::IsExtensionModifiable(context);
  }
};

// Upstream has no transformer for the WebRTC policy (PrefMapping's identity
// one serves it); this is the same, plus the remote profile rule.
class RemoteWebRtcPrefTransformer
    : public extensions::PrefTransformerInterface {
 public:
  // extensions::PrefTransformerInterface:
  std::optional<base::Value> ExtensionToBrowserPref(
      const base::Value& extension_pref,
      std::string& error,
      bool& bad_message) override {
    return extension_pref.Clone();
  }
  std::optional<base::Value> BrowserToExtensionPref(
      const base::Value& browser_pref,
      bool is_incognito_profile) override {
    return browser_pref.Clone();
  }
  bool IsExtensionModifiable(content::BrowserContext* context) const override {
    return ExtensionsMayChangeProxyPrefsIn(context);
  }
};

// Whether an extension holds an effective value of the remote prefs for
// `profile` or its Incognito in the profile's ExtensionPrefValueMap. Koan's
// extension pref store keeps those values out of a remote profile's prefs,
// so only the map can tell.
bool ExtensionHoldsRemotePrefs(Profile* profile) {
  const ExtensionPrefValueMap* values =
      ExtensionPrefValueMapFactory::GetForBrowserContext(profile);
  if (!values) {
    return false;
  }
  for (const char* pref : remote::ExtensionBlockedRemotePrefs()) {
    if (values->GetEffectivePrefValue(pref, /*incognito=*/false, nullptr) ||
        values->GetEffectivePrefValue(pref, /*incognito=*/true, nullptr)) {
      return true;
    }
  }
  return false;
}

// Removes every installed extension's control of the remote prefs in
// `profile` (a regular profile; the value map is shared with its Incognito),
// in all four scopes, as chrome.*.settings.clear() does
// (ExtensionPrefsHelper::RemoveExtensionControlledPref(), which also drops
// the value from the Preferences file). Only an extension that controls a
// pref is touched: ExtensionPrefValueMap CHECKs that an extension is
// registered with it before removing its value, and a controlling one is.
// When one goes, the next extension may take over, so it repeats until none
// controls the pref. The candidates are the installed extensions recorded in
// ExtensionPrefs as well as the registry's: at start-up an extension's stored
// values are in the map (ExtensionPrefs::InitPrefStore()) before the
// registry has the extension, and the removal needs only the map and
// ExtensionPrefs. Each extension is returned once, with its name if known.
std::vector<remote::RemovedExtension> RemoveExtensionControl(Profile* profile) {
  using ChromeSettingScope =
      extensions::ExtensionPrefsHelper::ChromeSettingScope;
  std::vector<remote::RemovedExtension> removed;
  ExtensionPrefValueMap* values =
      ExtensionPrefValueMapFactory::GetForBrowserContext(profile);
  extensions::ExtensionPrefsHelper* helper =
      extensions::ExtensionPrefsHelper::Get(profile);
  extensions::ExtensionPrefs* extension_prefs =
      extensions::ExtensionPrefs::Get(profile);
  extensions::ExtensionRegistry* registry =
      extensions::ExtensionRegistry::Get(profile);
  if (!values || !helper || !extension_prefs || !registry) {
    return removed;  // The controller then keeps the tunnel off.
  }
  // Every installed extension and its name: the registry's (localized)
  // where it has the extension, else the manifest's from the install record
  // (none for an unpacked extension), unless that is a raw "__MSG_...__"
  // placeholder of a localized one: then none, and the controller gets the
  // name when the extension loads (ProfileEntry::OnExtensionLoaded()).
  std::map<extensions::ExtensionId, std::string> candidates;
  for (const extensions::ExtensionPrefs::InstallRecord& record :
       extension_prefs->GetInstalledExtensionsInfo(
           /*include_component_extensions=*/true)) {
    const std::string* name =
        record.extension_manifest
            ? record.extension_manifest->FindString("name")
            : nullptr;
    candidates[record.extension_id] =
        name && !name->starts_with("__MSG_") ? *name : std::string();
  }
  for (const auto& extension : registry->GenerateInstalledExtensionsSet()) {
    candidates[extension->id()] = extension->name();
  }
  std::set<extensions::ExtensionId> recorded;
  for (const char* pref : remote::ExtensionBlockedRemotePrefs()) {
    std::set<extensions::ExtensionId> done;
    bool removed_one = true;
    while (removed_one) {
      removed_one = false;
      for (const auto& [id, name] : candidates) {
        bool from_incognito = false;
        if (done.contains(id) ||
            (!values->DoesExtensionControlPref(id, pref, &from_incognito) &&
             !values->DoesExtensionControlPref(id, pref, nullptr))) {
          continue;
        }
        for (ChromeSettingScope scope :
             {ChromeSettingScope::kRegular, ChromeSettingScope::kRegularOnly,
              ChromeSettingScope::kIncognitoPersistent,
              ChromeSettingScope::kIncognitoSessionOnly}) {
          helper->RemoveExtensionControlledPref(id, pref, scope);
        }
        done.insert(id);
        if (recorded.insert(id).second) {
          removed.push_back({id, name});
        }
        removed_one = true;
      }
    }
  }
  return removed;
}

// Whether `profile` is the one --koan-remote-profile is for: the folder
// --profile-directory names, else the last used profile's.
bool IsSwitchTarget(Profile* profile) {
  const base::CommandLine& command_line =
      *base::CommandLine::ForCurrentProcess();
  if (command_line.HasSwitch(switches::kProfileDirectory)) {
    return profile->GetPath().BaseName() ==
           command_line.GetSwitchValuePath(switches::kProfileDirectory);
  }
  ProfileManager* manager = g_browser_process->profile_manager();
  return manager && profile->GetPath() == manager->GetLastUsedProfileDir();
}

class ShellLink;

// One regular profile: a controller while its setting makes it remote, and
// the shells of its windows (ShellLink).
class ProfileEntry : public extensions::ExtensionRegistryObserver,
                     public ExtensionPrefValueMap::Observer {
 public:
  explicit ProfileEntry(Profile* profile) : profile_(profile) {
    registrar_.Init(profile->GetPrefs());
    registrar_.Add(remote::kRemotePref,
                   base::BindRepeating(&ProfileEntry::OnSettingChanged,
                                       base::Unretained(this)));
    OnSettingChanged();
    // Koan's extension pref store keeps an extension's value of the remote
    // prefs out of a remote profile's prefs, so its arrival changes no pref
    // the controller watches: an extension's stored values loading, an
    // extension enabled again, a value set through an API whose transformer
    // Koan doesn't wrap (proxyOverrideRulesPrivate). Watch the map itself,
    // and check again when the extension system is ready and whenever an
    // extension loads.
    if (ExtensionPrefValueMap* values =
            ExtensionPrefValueMapFactory::GetForBrowserContext(profile)) {
      value_map_.Observe(values);
    }
    if (extensions::ExtensionRegistry* registry =
            extensions::ExtensionRegistry::Get(profile)) {
      extension_registry_.Observe(registry);
    }
    if (extensions::ExtensionSystem* system =
            extensions::ExtensionSystem::Get(profile)) {
      system->ready().Post(FROM_HERE,
                           base::BindOnce(&ProfileEntry::RecheckExtensions,
                                          weak_factory_.GetWeakPtr()));
    }
  }
  ProfileEntry(const ProfileEntry&) = delete;
  ProfileEntry& operator=(const ProfileEntry&) = delete;
  ~ProfileEntry() override {
    // The shells' links see the entry gone; nothing more is sent to them.
    weak_factory_.InvalidateWeakPtrs();
    shells_.clear();
    value_map_.Reset();
    extension_registry_.Reset();
    registrar_.RemoveAll();
    // Before the platform it uses; leaves the prefs at rest.
    DestroyController();
  }

  base::WeakPtr<ProfileEntry> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

  // The shells -------------------------------------------------------------

  void AddShell(ShellLink* shell) {
    shells_.insert(shell);
    if (prompts_) {
      prompts_->SetShellCount(static_cast<int>(shells_.size()));
    }
  }
  void RemoveShell(ShellLink* shell) {
    shells_.erase(shell);
    if (prompts_) {
      prompts_->SetShellCount(static_cast<int>(shells_.size()));
    }
  }

  base::Value State(bool off_the_record) const {
    base::DictValue value =
        remote::RemoteShellValue(controller_ ? &controller_->status() : nullptr,
                                 TunnelsAvailable(), off_the_record);
    // The shell's words for "unavailable" and for some failures differ in
    // the Flatpak.
    value.Set("sandboxed", IsSandboxed());
    return base::Value(std::move(value));
  }
  base::Value Prompts() const {
    return base::Value(prompts_ ? prompts_->Prompts() : base::ListValue());
  }

  // The shell's commands, their arguments already checked.
  remote::RemoteConnectRefusal Connect(const std::string& destination,
                                       bool off_the_record) {
    if (off_the_record) {
      return remote::RemoteConnectRefusal::kIncognito;
    }
    if (!TunnelsAvailable()) {
      return remote::RemoteConnectRefusal::kUnavailable;
    }
    PrefService* prefs = profile_->GetPrefs();
    if (controller_ && remote::GetRemoteSshText(*prefs) == destination) {
      // Already this host. While something else holds the proxy a fresh
      // attempt does nothing (Reconnect()), so the shell says why.
      if (controller_->status().overridden()) {
        return remote::RemoteConnectRefusal::kOverridden;
      }
      // The user asks for a fresh attempt.
      controller_->Reconnect();
      return remote::RemoteConnectRefusal::kNone;
    }
    // A new host or a profile that wasn't remote: the setting's change makes
    // the controller follow (OnSettingChanged()).
    return remote::SetRemoteSsh(*prefs, destination)
               ? remote::RemoteConnectRefusal::kNone
               : remote::RemoteConnectRefusal::kInvalid;
  }
  void Disconnect() {
    // OnSettingChanged() destroys the controller, which puts the proxy and
    // WebRTC values back at once.
    remote::ClearRemote(*profile_->GetPrefs());
  }
  void Reconnect() {
    if (controller_) {
      controller_->Reconnect();
    }
  }
  void ForgetHostKey() {
    if (!controller_ || !platform_) {
      return;
    }
    const remote::SshTunnelStatus& tunnel = controller_->status().tunnel;
    if (tunnel.state != remote::SshTunnelState::kFailed ||
        tunnel.failure != remote::SshFailure::kHostKeyChanged ||
        tunnel.saved_key.where != remote::SshSavedHostKey::Where::kKoanFile) {
      return;
    }
    platform_->ForgetSavedHostKey(
        tunnel.saved_key.name, base::BindOnce(&ProfileEntry::OnHostKeyForgotten,
                                              weak_factory_.GetWeakPtr()));
  }
  bool Reply(remote::ShellSshReply reply) {
    return prompts_ && prompts_->Reply(std::move(reply));
  }

  void AddOffTheRecordProfile(Profile* otr) {
    otr_prefs_.insert(otr->GetPrefs());
    if (controller_) {
      controller_->AddOffTheRecordPrefs(otr->GetPrefs());
    }
  }
  void RemoveOffTheRecordProfile(Profile* otr) {
    otr_prefs_.erase(otr->GetPrefs());
    if (controller_) {
      controller_->RemoveOffTheRecordPrefs(otr->GetPrefs());
    }
  }

  // Whether the profile or its Incognito has a window with a tab.
  void Recount() {
    if (!controller_) {
      return;
    }
    bool has_tabs = false;
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* browser) {
          TabStripModel* model = browser->GetTabStripModel();
          if (browser->GetProfile()->GetOriginalProfile() == profile_ &&
              model && model->count() > 0) {
            has_tabs = true;
            return false;
          }
          return true;
        });
    controller_->SetHasTabs(has_tabs);
  }

  // extensions::ExtensionRegistryObserver:
  void OnExtensionLoaded(content::BrowserContext* browser_context,
                         const extensions::Extension* extension) override {
    if (controller_) {
      // An extension removed before it loaded may be recorded by id only.
      controller_->SetRemovedExtensionName(extension->id(), extension->name());
    }
    // Posted: not inside the registry's own notification.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&ProfileEntry::RecheckExtensions,
                                  weak_factory_.GetWeakPtr()));
  }
  void OnShutdown(extensions::ExtensionRegistry* registry) override {
    extension_registry_.Reset();
  }

  // ExtensionPrefValueMap::Observer:
  void OnPrefValueChanged(const std::string& key) override {
    // Posted: never inside the map's own notification, which the removal
    // would change. One check for many keys.
    if (!controller_ || recheck_pending_ ||
        !remote::IsExtensionBlockedRemotePref(key)) {
      return;
    }
    recheck_pending_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&ProfileEntry::RecheckExtensions,
                                  weak_factory_.GetWeakPtr()));
  }
  void OnInitializationCompleted() override {}
  void OnExtensionPrefValueMapDestruction() override { value_map_.Reset(); }

 private:
  // Only a remote profile has a controller; Update() does nothing new when
  // no extension controls the prefs.
  void RecheckExtensions() {
    recheck_pending_ = false;
    if (controller_) {
      controller_->Recheck();
    }
  }

  void OnSettingChanged() {
    PrefService* prefs = profile_->GetPrefs();
    if (!remote::IsRemote(*prefs)) {
      // The destructor gives the prefs back what they held before. With no
      // controller (the setting went while Koan was not running, or before
      // this entry existed, after the load hook wrote DOWN) the restore is
      // done here; it does nothing when nothing was saved.
      DestroyController();
      remote::RestoreProxyPrefs(*prefs);
      // The user's values are back; then an extension's value of the
      // remote prefs, if one is left, may be the effective one again.
      remote::UpdateExtensionPrefStores(profile_.get());
      return;
    }
    if (controller_) {
      return;  // The controller follows a new host itself.
    }
    // The profile became remote (or was at load, where this changes
    // nothing). DOWN goes into the user store first, while an extension's
    // value may still be the effective one, so the store's change below
    // makes DOWN, never the user's old value, the next value anything reads.
    // Then the extension pref stores drop every extension's value of the
    // remote prefs, and the controller removes that control for good and
    // records the extension.
    remote::WriteRemoteProxy(*prefs, std::nullopt);
    remote::UpdateExtensionPrefStores(profile_.get());
    if (TunnelsAvailable() && !platform_) {
      // Where the askpass helper goes if the temporary folder is noexec.
      platform_ = std::make_unique<remote::SshTunnelPlatformPosix>(
          profile_->GetPath().AppendASCII("KoanSsh"),
          SandboxKnownHostsFile(*profile_));
    }
    RemoteProfileController::Params params;
    params.prefs = prefs;
    params.platform = platform_.get();
    // ssh's questions wait for the shells of the profile's windows.
    auto prompts =
        std::make_unique<remote::ShellSshPromptDelegate>(base::BindRepeating(
            &ProfileEntry::NotifyPrompts, weak_factory_.GetWeakPtr()));
    prompts->SetShellCount(static_cast<int>(shells_.size()));
    prompts_ = prompts.get();
    params.prompts = std::move(prompts);
    params.reload_failed_tabs = base::BindRepeating(
        &ProfileEntry::ReloadFailedTabs, weak_factory_.GetWeakPtr());
    // The entry owns the controller, so the profile outlives the callback.
    params.remove_extension_control = base::BindRepeating(
        &RemoveExtensionControl, base::Unretained(profile_.get()));
    params.extension_control = base::BindRepeating(
        &ExtensionHoldsRemotePrefs, base::Unretained(profile_.get()));
    controller_ = std::make_unique<RemoteProfileController>(std::move(params));
    status_subscription_ =
        controller_->AddStatusChangedCallback(base::BindRepeating(
            &ProfileEntry::NotifyState, weak_factory_.GetWeakPtr()));
    for (PrefService* otr_prefs : otr_prefs_) {
      controller_->AddOffTheRecordPrefs(otr_prefs);
    }
    Recount();
    NotifyState();
  }

  // Koan's known_hosts no longer lists the host: the next attempt asks about
  // the key in the Trust dialog.
  void OnHostKeyForgotten(bool forgotten) {
    if (!forgotten) {
      LOG(WARNING) << "Remote profile: Koan couldn't remove the host's key "
                      "from its own known_hosts";
      return;
    }
    if (controller_) {
      controller_->Reconnect();
    }
  }

  // The controller and the prompt delegate it owns go; the shells hear that
  // the profile is direct and that no prompt waits.
  void DestroyController() {
    if (!controller_) {
      return;
    }
    status_subscription_ = {};
    prompts_ = nullptr;
    controller_.reset();
    NotifyState();
    NotifyPrompts();
  }

  void NotifyState();
  void NotifyPrompts();

  // Tabs opened before the tunnel was up show an error page: load them now.
  void ReloadFailedTabs() {
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* browser) {
          TabStripModel* model = browser->GetTabStripModel();
          if (browser->GetProfile()->GetOriginalProfile() != profile_ ||
              !model) {
            return true;
          }
          for (int i = 0; i < model->count(); ++i) {
            content::WebContents* contents =
                model->GetTabAtIndex(i)->GetContents();
            content::NavigationEntry* last =
                contents->GetController().GetLastCommittedEntry();
            if (last && last->GetPageType() == content::PAGE_TYPE_ERROR) {
              contents->GetController().Reload(content::ReloadType::NORMAL,
                                               /*check_for_repost=*/true);
            }
          }
          return true;
        });
  }

  const raw_ptr<Profile> profile_;
  PrefChangeRegistrar registrar_;
  std::set<raw_ptr<PrefService>> otr_prefs_;
  // Before the controller, which uses it.
  std::unique_ptr<remote::SshTunnelPlatformPosix> platform_;
  std::unique_ptr<RemoteProfileController> controller_;
  // The controller's prompt delegate, while it exists.
  raw_ptr<remote::ShellSshPromptDelegate> prompts_ = nullptr;
  base::CallbackListSubscription status_subscription_;
  // The shells of the profile's windows that listen.
  base::flat_set<raw_ptr<ShellLink>> shells_;
  base::ScopedObservation<extensions::ExtensionRegistry,
                          extensions::ExtensionRegistryObserver>
      extension_registry_{this};
  base::ScopedObservation<ExtensionPrefValueMap,
                          ExtensionPrefValueMap::Observer>
      value_map_{this};
  bool recheck_pending_ = false;
  base::WeakPtrFactory<ProfileEntry> weak_factory_{this};
};

// One window's shell: what it sees of its profile's remote, and its commands.
class ShellLink : public RemoteProfileShell {
 public:
  ShellLink(base::WeakPtr<ProfileEntry> entry,
            bool off_the_record,
            base::RepeatingClosure on_state,
            base::RepeatingClosure on_prompts)
      : entry_(std::move(entry)),
        off_the_record_(off_the_record),
        on_state_(std::move(on_state)),
        on_prompts_(std::move(on_prompts)) {
    if (entry_) {
      entry_->AddShell(this);
    }
  }
  ShellLink(const ShellLink&) = delete;
  ShellLink& operator=(const ShellLink&) = delete;
  ~ShellLink() override {
    if (entry_) {
      entry_->RemoveShell(this);
    }
  }

  void StateChanged() { on_state_.Run(); }
  void PromptsChanged() { on_prompts_.Run(); }

  // RemoteProfileShell:
  base::Value State() const override {
    // A profile Koan doesn't follow (guest, the profile picker's) can't be
    // remote and can't be made remote.
    return entry_ ? entry_->State(off_the_record_)
                  : base::Value(remote::RemoteShellValue(
                        nullptr, /*available=*/false, off_the_record_));
  }
  base::Value Prompts() const override {
    return entry_ ? entry_->Prompts() : base::Value(base::ListValue());
  }
  remote::RemoteConnectRefusal Connect(
      const std::string& destination) override {
    // A profile Koan doesn't follow can't be remote.
    return entry_ ? entry_->Connect(destination, off_the_record_)
                  : remote::RemoteConnectRefusal::kUnavailable;
  }
  void Disconnect() override {
    if (entry_) {
      entry_->Disconnect();
    }
  }
  void Reconnect() override {
    if (entry_) {
      entry_->Reconnect();
    }
  }
  void ForgetHostKey() override {
    if (entry_) {
      entry_->ForgetHostKey();
    }
  }
  remote::SshReplyRefusal Reply(const base::ListValue& args) override {
    base::expected<remote::ShellSshReply, remote::SshReplyRefusal> reply =
        remote::ParseShellSshReply(args);
    if (!reply.has_value()) {
      return reply.error();
    }
    return entry_ && entry_->Reply(std::move(reply).value())
               ? remote::SshReplyRefusal::kNone
               : remote::SshReplyRefusal::kGone;
  }

 private:
  const base::WeakPtr<ProfileEntry> entry_;
  const bool off_the_record_;
  const base::RepeatingClosure on_state_;
  const base::RepeatingClosure on_prompts_;
};

// Out of line: they need ShellLink. A copy of the set, since a shell's
// callback could end its link.
void ProfileEntry::NotifyState() {
  for (ShellLink* shell : base::flat_set<raw_ptr<ShellLink>>(shells_)) {
    if (shells_.contains(shell)) {
      shell->StateChanged();
    }
  }
}

void ProfileEntry::NotifyPrompts() {
  for (ShellLink* shell : base::flat_set<raw_ptr<ShellLink>>(shells_)) {
    if (shells_.contains(shell)) {
      shell->PromptsChanged();
    }
  }
}

// The concrete Host lines of the config file --koan-ssh-config names, or of
// the user's ~/.ssh/config and its Includes. Blocking.
std::vector<std::string> ReadPickerHosts(const base::FilePath& config) {
  constexpr size_t kMaxHosts = 500;
  std::vector<std::string> hosts;
  if (config.empty()) {
    hosts = remote::ReadSshConfigHosts(base::GetHomeDir());
  } else {
    std::string text;
    if (remote::ReadSshConfigText(config, &text)) {
      std::set<std::string> seen;
      for (std::string& host : remote::ParseSshConfig(text).host_patterns) {
        if (remote::IsConcreteSshHost(host) && seen.insert(host).second) {
          hosts.push_back(std::move(host));
        }
      }
    }
  }
  if (hosts.size() > kMaxHosts) {
    hosts.resize(kMaxHosts);
  }
  return hosts;
}

using HostsCallback = base::OnceCallback<void(std::vector<std::string>)>;

// Who waits for the picker's read under way (ListSshConfigHosts()). UI
// thread.
std::vector<HostsCallback>& PickerHostsCallbacks() {
  static base::NoDestructor<std::vector<HostsCallback>> callbacks;
  return *callbacks;
}

void OnPickerHostsRead(std::vector<std::string> hosts) {
  std::vector<HostsCallback> callbacks =
      std::exchange(PickerHostsCallbacks(), {});
  for (HostsCallback& callback : callbacks) {
    std::move(callback).Run(hosts);
  }
}

// Every regular profile's entry, and the windows whose tabs count.
class RemoteProfiles : public ProfileManagerObserver,
                       public ProfileObserver,
                       public BrowserCollectionObserver,
                       public TabStripModelObserver {
 public:
  static RemoteProfiles& Get() {
    static base::NoDestructor<RemoteProfiles> remote_profiles;
    return *remote_profiles;
  }

  // The entry of `profile` (a regular profile), or null.
  ProfileEntry* EntryFor(Profile* profile) {
    auto it = entries_.find(profile);
    return it == entries_.end() ? nullptr : it->second.get();
  }

  void Start(ProfileManager* manager) {
    profile_manager_.Observe(manager);
    GlobalBrowserCollection* browsers = GlobalBrowserCollection::GetInstance();
    browsers_.Observe(browsers);
    for (Profile* profile : manager->GetLoadedProfiles()) {
      OnProfileAdded(profile);
    }
    browsers->ForEach([this](BrowserWindowInterface* browser) {
      OnBrowserCreated(browser);
      return true;
    });
  }

  // ProfileManagerObserver:
  void OnProfileAdded(Profile* profile) override {
    // Guest and the profile picker's system profile load no user pages;
    // Incognito follows its original profile.
    if (!profile->IsRegularProfile() || profile->IsGuestSession() ||
        profile->IsSystemProfile() || entries_.contains(profile)) {
      return;
    }
    ApplySwitch(profile);
    profiles_.AddObservation(profile);
    auto& entry = entries_[profile];
    entry = std::make_unique<ProfileEntry>(profile);
    for (Profile* otr : profile->GetAllOffTheRecordProfiles()) {
      OnOffTheRecordProfileCreated(otr);
    }
  }

  // Teardown destroys the profile manager (every window is gone by then)
  // before GlobalFeatures, which owns the browser collection; this object is
  // never destroyed, so its observations go now.
  void OnProfileManagerDestroying() override {
    entries_.clear();
    profiles_.RemoveAllObservations();
    browsers_.Reset();
    profile_manager_.Reset();
  }

  // ProfileObserver:
  void OnOffTheRecordProfileCreated(Profile* off_the_record) override {
    auto it = entries_.find(off_the_record->GetOriginalProfile());
    if (it == entries_.end() || profiles_.IsObservingSource(off_the_record)) {
      return;
    }
    profiles_.AddObservation(off_the_record);
    it->second->AddOffTheRecordProfile(off_the_record);
  }

  void OnProfileWillBeDestroyed(Profile* profile) override {
    profiles_.RemoveObservation(profile);
    if (profile->IsOffTheRecord()) {
      auto it = entries_.find(profile->GetOriginalProfile());
      if (it != entries_.end()) {
        it->second->RemoveOffTheRecordProfile(profile);
      }
      return;
    }
    // Stops ssh and leaves the proxy pref DOWN before the prefs are saved.
    entries_.erase(profile);
  }

  // BrowserCollectionObserver:
  void OnBrowserCreated(BrowserWindowInterface* browser) override {
    if (TabStripModel* model = browser->GetTabStripModel()) {
      model->AddObserver(this);
    }
    ScheduleRecount();
  }
  void OnBrowserClosed(BrowserWindowInterface* browser) override {
    ScheduleRecount();
  }

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override {
    if (change.type() == TabStripModelChange::kInserted ||
        change.type() == TabStripModelChange::kRemoved) {
      ScheduleRecount();
    }
  }
  void OnTabStripModelDestroyed(TabStripModel* model) override {
    model->RemoveObserver(this);
    ScheduleRecount();
  }

 private:
  friend class base::NoDestructor<RemoteProfiles>;

  RemoteProfiles() = default;
  ~RemoteProfiles() override = default;

  // --koan-remote-profile or --koan-clear-remote-profile, once, on the
  // profile it is for, before the profile's entry exists. The load hook
  // (remote::ApplyRemotePrefsWhenLoaded()) applies it first, before the
  // profile's extensions and network contexts, whenever it can tell the
  // profile (always, given Local State); this is only for when it could not,
  // and does nothing once the hook has applied it.
  void ApplySwitch(Profile* profile) {
    const base::CommandLine& command_line =
        *base::CommandLine::ForCurrentProcess();
    if ((!command_line.HasSwitch(remote::kRemoteProfileSwitch) &&
         !command_line.HasSwitch(remote::kClearRemoteProfileSwitch)) ||
        !IsSwitchTarget(profile) || !remote::ClaimRemoteProfileSwitch()) {
      return;
    }
    remote::ApplyRemoteProfileSwitch(*profile->GetPrefs(), command_line);
  }

  // Posted: a tab strip notification can't change tabs, and one window
  // closing removes many tabs.
  void ScheduleRecount() {
    if (recount_pending_) {
      return;
    }
    recount_pending_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&RemoteProfiles::Recount, weak_factory_.GetWeakPtr()));
  }

  void Recount() {
    recount_pending_ = false;
    for (auto& [profile, entry] : entries_) {
      entry->Recount();
    }
  }

  base::ScopedObservation<ProfileManager, ProfileManagerObserver>
      profile_manager_{this};
  base::ScopedObservation<GlobalBrowserCollection, BrowserCollectionObserver>
      browsers_{this};
  base::ScopedMultiSourceObservation<Profile, ProfileObserver> profiles_{this};
  std::map<raw_ptr<Profile>, std::unique_ptr<ProfileEntry>> entries_;
  bool recount_pending_ = false;
  base::WeakPtrFactory<RemoteProfiles> weak_factory_{this};
};

}  // namespace

void StartRemoteProfiles() {
  ProfileManager* manager = g_browser_process->profile_manager();
  if (!manager) {
    return;
  }
  RemoteProfiles::Get().Start(manager);
}

std::unique_ptr<RemoteProfileShell> ConnectRemoteProfileShell(
    Profile* profile,
    base::RepeatingClosure on_state,
    base::RepeatingClosure on_prompts) {
  ProfileEntry* entry =
      profile ? RemoteProfiles::Get().EntryFor(profile->GetOriginalProfile())
              : nullptr;
  return std::make_unique<ShellLink>(
      entry ? entry->GetWeakPtr() : base::WeakPtr<ProfileEntry>(),
      profile && profile->IsOffTheRecord(), std::move(on_state),
      std::move(on_prompts));
}

void ListSshConfigHosts(
    base::OnceCallback<void(std::vector<std::string>)> callback) {
  if (!TunnelsAvailable()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(std::move(callback), std::vector<std::string>()));
    return;
  }
  // ssh reads that file instead of the user's (koan_ssh_command.h), so the
  // picker offers its hosts.
  const base::CommandLine& command_line =
      *base::CommandLine::ForCurrentProcess();
  base::FilePath config;
  if (command_line.HasSwitch(remote::kSshConfigSwitch)) {
    config = command_line.GetSwitchValuePath(remote::kSshConfigSwitch);
  }
  std::vector<HostsCallback>& waiting = PickerHostsCallbacks();
  waiting.push_back(std::move(callback));
  if (waiting.size() > 1) {
    return;  // A read is under way: its result is shared.
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
      base::BindOnce(&ReadPickerHosts, config),
      base::BindOnce(&OnPickerHostsRead));
}

std::unique_ptr<extensions::PrefTransformerInterface>
CreateProxyPrefTransformer() {
  return std::make_unique<RemoteProxyPrefTransformer>();
}

std::unique_ptr<extensions::PrefTransformerInterface>
CreateWebRtcPrefTransformer() {
  return std::make_unique<RemoteWebRtcPrefTransformer>();
}

}  // namespace koan
