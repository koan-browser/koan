// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_REMOTE_KOAN_REMOTE_PROFILE_CONTROLLER_H_
#define KOAN_BROWSER_REMOTE_KOAN_REMOTE_PROFILE_CONTROLLER_H_

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "components/prefs/pref_change_registrar.h"
#include "koan/browser/remote/koan_remote_prefs.h"
#include "koan/browser/remote/koan_ssh_askpass.h"
#include "koan/browser/remote/koan_ssh_tunnel.h"

class PrefService;

namespace base {
class CommandLine;
}

namespace koan::remote {

class SshTunnelSystemEvents;

// An extension whose control of a remote profile's proxy, WebRTC policy or
// proxy override rules Koan removed.
struct RemovedExtension {
  std::string id;
  std::string name;

  friend bool operator==(const RemovedExtension&,
                         const RemovedExtension&) = default;
};

// A remote profile's state, for the shell and Settings (slice 2) and the log.
struct RemoteProfileStatus {
  RemoteProfileStatus();
  RemoteProfileStatus(const RemoteProfileStatus&);
  RemoteProfileStatus& operator=(const RemoteProfileStatus&);
  ~RemoteProfileStatus();

  // The setting's ssh destination, as the user typed it.
  std::string host;
  // `host` is a destination ParseSshDestination() accepts. When it isn't,
  // there is no tunnel and the profile's proxy pref stays DOWN.
  bool valid = false;
  // False where Koan can't run a tunnel (inside a Flatpak whose sandbox has
  // no SSH agent socket): no tunnel, and the proxy pref stays DOWN.
  bool available = true;
  // The tunnel's own state; kFailed when there is no tunnel (`valid` or
  // `available` false).
  SshTunnelStatus tunnel;
  // Who keeps the profile's effective proxy or WebRTC policy from being
  // Koan's: the state "Overridden". While it isn't kNone the profile's
  // traffic may go direct, no tunnel runs (nothing would use it), the proxy
  // pref stays DOWN, and the profile is never reported or logged connected.
  // When the override goes (a policy can), the tunnel starts again if the
  // profile has a tab, unless it had failed (it keeps its failure and waits
  // for Reconnect()); a restart soon after the previous one waits the
  // tunnel's backoff (kFirstRetryDelay, doubling, at most kMaxRetryDelay).
  ProxyOverride overridden_by = ProxyOverride::kNone;
  // An extension holds a value of the proxy, WebRTC policy or override rules
  // and Koan could not remove it: overridden_by is kExtension, so no tunnel
  // runs. (Koan's extension pref store keeps the value out of the profile's
  // prefs either way.)
  bool blocked_by_extension = false;
  // The extensions whose control of those prefs Koan removed while the
  // profile was remote, oldest first, for the shell to show (slice 2). The
  // name is empty until it is known: an extension removed at start-up, before
  // it loaded, whose manifest name is a "__MSG_...__" placeholder, gets it
  // from SetRemovedExtensionName().
  std::vector<RemovedExtension> removed_extensions;
  // The port the profile's proxy pref names: the tunnel's while connected,
  // else nullopt (the pref is DOWN, kDownServer).
  std::optional<uint16_t> pref_port;

  // Connected, and nothing overrides Koan's proxy.
  bool connected() const;
  // Something overrides Koan's proxy (overridden_by isn't kNone).
  bool overridden() const;
};

// One remote profile (#445): runs its SSH tunnel while it has tabs, writes
// its proxy and WebRTC prefs from the tunnel's state (koan_remote_prefs.h),
// watches who else controls them, and owns the tunnel's prompt delegate.
// No Views and no Profile: the owner (koan_remote_profiles.cc) gives it the
// profile's PrefService, counts the profile's tabs and reloads its failed
// tabs, so it is unit tested with the fakes.
//
// Exists exactly while the profile is remote. Its destructor leaves the
// prefs at rest: DOWN if the profile is still remote (Koan quits,
// the profile goes), or the values from before Koan took them if the setting
// was removed.
//
// The tunnel starts when the profile has a tab (a blank new tab counts) and
// stops kStopAfterLastTab after its last tab closes. A failed tunnel waits
// for Reconnect() (a changed host key, a cancelled sign-in). While the
// profile is overridden (RemoteProfileStatus::overridden_by) no tunnel runs.
//
// Fail closed against extensions: when an extension holds a value of the
// proxy, WebRTC policy or proxy override rules of the profile or of its
// Incognito (Params' extension_control, or an extension's value in the
// prefs), the controller has Params' remove_extension_control take it away
// and records the extension. If that can't be done, no tunnel runs and the
// profile stays DOWN until the extension's value is gone.
class RemoteProfileController : public SshTunnel::Observer {
 public:
  // How long a tunnel stays up after the profile's last tab closed, so that
  // closing one tab and opening another doesn't sign in again.
  static constexpr base::TimeDelta kStopAfterLastTab = base::Seconds(30);
  // The most passes one Update() runs. Koan's own work settles in a few;
  // past this something keeps changing the state on every pass, and
  // Update() writes DOWN, logs an error and returns.
  static constexpr int kMaxUpdatePasses = 16;

  struct Params {
    Params();
    Params(Params&&);
    Params& operator=(Params&&);
    ~Params();

    // The profile's prefs. Must outlive the controller.
    raw_ptr<PrefService> prefs = nullptr;
    // Null where Koan can't run tunnels (RemoteProfileStatus::available).
    // Must outlive the controller.
    raw_ptr<SshTunnelPlatform> platform = nullptr;
    // ssh's questions. Never null.
    std::unique_ptr<SshPromptDelegate> prompts;
    // Reloads the profile's tabs that show an error page; run after the
    // tunnel connects (posted).
    base::RepeatingClosure reload_failed_tabs;
    // Removes every extension's control of ExtensionBlockedRemotePrefs() in
    // the profile, regular and Incognito scopes, and returns the extensions
    // it removed it from. Null means Koan can't: an extension's control then
    // keeps the tunnel off. May change the prefs synchronously.
    base::RepeatingCallback<std::vector<RemovedExtension>()>
        remove_extension_control;
    // Whether an extension holds an effective value of
    // ExtensionBlockedRemotePrefs() for the profile or its Incognito in the
    // profile's ExtensionPrefValueMap. Koan's extension pref store keeps
    // those values out of a remote profile's prefs, so the prefs can't tell.
    // Null: only the prefs are looked at.
    base::RepeatingCallback<bool()> extension_control;
    // The browser process's command line (proxy switches). Must outlive the
    // controller.
    raw_ptr<const base::CommandLine> command_line = nullptr;
    // Whether to follow sleep, wake and network changes (off in unit tests
    // of the controller itself).
    bool system_events = true;
  };

  explicit RemoteProfileController(Params params);
  RemoteProfileController(const RemoteProfileController&) = delete;
  RemoteProfileController& operator=(const RemoteProfileController&) = delete;
  ~RemoteProfileController() override;

  const RemoteProfileStatus& status() const { return status_; }

  // Runs `callback` after every change of status(). The callback may call
  // Reconnect() or change the profile's host; it must not destroy the
  // controller (nor remove the profile's setting, which makes the owner
  // destroy it): post that.
  base::CallbackListSubscription AddStatusChangedCallback(
      base::RepeatingClosure callback);

  // Whether the profile (its windows, Incognito's included) has a tab.
  void SetHasTabs(bool has_tabs);
  // The user's Reconnect (slice 2's button): starts a stopped or failed
  // tunnel, or a fresh attempt now, and resets the retry backoff either way
  // (SshTunnel::Start() and SshTunnel::Reconnect() do), so the next failure
  // waits SshTunnel::kFirstRetryDelay again. Nothing while overridden.
  void Reconnect();

  // Runs the checks again: removes an extension's control, finds overrides
  // and writes the prefs. For events the prefs don't announce: the owner
  // calls it when the extension system is ready and when an extension loads,
  // so an extension that wasn't in the registry when the controller was made
  // doesn't keep the profile blocked for good.
  void Recheck();

  // The name of an extension in status().removed_extensions, once it has
  // loaded (its localized name). Replaces an empty name only; nothing for
  // another id or an empty `name`.
  void SetRemovedExtensionName(std::string_view id, std::string_view name);

  // An off-the-record profile of the profile: its prefs read the profile's
  // proxy value, but its own extension store can override it, so it is
  // watched too. `prefs` must stay valid until removed.
  void AddOffTheRecordPrefs(PrefService* prefs);
  void RemoveOffTheRecordPrefs(PrefService* prefs);

  SshTunnel* tunnel_for_testing() { return tunnel_.get(); }

 private:
  // SshTunnel::Observer:
  void OnSshTunnelStatusChanged(const SshTunnelStatus& status) override;

  // The setting changed: a new host is a new tunnel.
  void OnSettingChanged();
  // Makes the tunnel for status_.host, or none.
  void ResetTunnel();
  void DestroyRetiredTunnels();
  // Writes DOWN at once (the tunnel's old port is no longer ssh's).
  void WriteDownNow();
  // Writes the prefs for the tunnel's state, removes extensions' control and
  // finds overrides, then announces the status. A call made while it runs
  // (Koan's own pref write, an extension's control going, a status callback
  // that calls Reconnect() or changes the host) is not dropped: Update()
  // runs again once the current pass is done, up to kMaxUpdatePasses.
  void Update();
  void UpdateOnce();
  // Whether an extension controls the remote prefs of the profile or of one
  // of its off-the-record profiles.
  bool AnyExtensionControl() const;
  // Asks remove_extension_control_ and records what it removed; logs each
  // extension once.
  void RemoveExtensionControl();
  // Starts the tunnel if it is stopped, the profile has a tab and nothing
  // overrides the profile's proxy.
  void StartTunnel();
  // The override went: starts a tunnel the override stopped (not a failed
  // one), at once the first time, else after the tunnel's backoff, so a
  // policy that comes and goes doesn't start ssh each time.
  void RestartAfterOverride();
  void StopTunnel();
  void Notify();

  const raw_ref<PrefService> prefs_;
  const raw_ptr<SshTunnelPlatform> platform_;
  std::unique_ptr<SshPromptDelegate> prompts_;
  const base::RepeatingClosure reload_failed_tabs_;
  const base::RepeatingCallback<std::vector<RemovedExtension>()>
      remove_extension_control_;
  const base::RepeatingCallback<bool()> extension_control_;
  const raw_ref<const base::CommandLine> command_line_;
  const bool system_events_;

  RemoteProfileStatus status_;
  bool has_tabs_ = false;
  // status_.connected() at the end of the last pass (failed tabs reload when
  // it turns true).
  bool was_connected_ = false;
  // Update() is running; a nested call only sets update_again_.
  bool updating_ = false;
  bool update_again_ = false;

  PrefChangeRegistrar registrar_;
  std::map<raw_ptr<PrefService>, std::unique_ptr<PrefChangeRegistrar>>
      otr_registrars_;
  base::RepeatingClosureList status_callbacks_;
  base::OneShotTimer stop_timer_;
  // RestartAfterOverride()'s wait; no tunnel starts while it runs, except
  // through Reconnect().
  base::OneShotTimer restart_timer_;
  // Restarts after an override that came within SshTunnel::kStableConnection
  // of the previous one, and when the last one started.
  int override_restarts_ = 0;
  base::TimeTicks last_override_restart_;
  // The tunnel calls prompts_ until it goes, so it is declared after it; the
  // system events point at the tunnel, so they go first.
  std::unique_ptr<SshTunnel> tunnel_;
  // Tunnels of a previous host, stopped, until a posted task destroys them.
  std::vector<std::unique_ptr<SshTunnel>> retired_tunnels_;
  std::unique_ptr<SshTunnelSystemEvents> events_;

  base::WeakPtrFactory<RemoteProfileController> weak_factory_{this};
};

// The prompt UI until the shell has one (#445 slice 2): every question is
// refused. A secret is cancelled, which makes the tunnel kill ssh, so ssh
// never sends an empty password or code; a host key or yes/no question gets
// "no". A remote profile then connects only with a key ssh can use without
// asking (the agent, or a key without a passphrase) and a host key in
// known_hosts.
class CancellingSshPromptDelegate : public SshPromptDelegate {
 public:
  CancellingSshPromptDelegate();
  CancellingSshPromptDelegate(const CancellingSshPromptDelegate&) = delete;
  CancellingSshPromptDelegate& operator=(const CancellingSshPromptDelegate&) =
      delete;
  ~CancellingSshPromptDelegate() override;

  // SshPromptDelegate:
  void ShowSshPrompt(int id,
                     std::string_view destination,
                     const SshPrompt& prompt,
                     SshPromptReplyCallback reply) override;
  void CancelSshPrompt(int id) override;
};

}  // namespace koan::remote

#endif  // KOAN_BROWSER_REMOTE_KOAN_REMOTE_PROFILE_CONTROLLER_H_
