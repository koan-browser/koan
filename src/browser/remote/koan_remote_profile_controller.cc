// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_remote_profile_controller.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "base/auto_reset.h"
#include "base/check.h"
#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/proxy_config/proxy_config_pref_names.h"
#include "koan/browser/remote/koan_ssh_askpass.h"
#include "koan/browser/remote/koan_ssh_command.h"
#include "koan/browser/remote/koan_ssh_tunnel_system_events.h"

namespace koan::remote {

namespace {

const char* StateName(SshTunnelState state) {
  switch (state) {
    case SshTunnelState::kStopped:
      return "stopped";
    case SshTunnelState::kConnecting:
      return "connecting";
    case SshTunnelState::kNeedsInput:
      return "needs input";
    case SshTunnelState::kConnected:
      return "connected";
    case SshTunnelState::kRetrying:
      return "retrying";
    case SshTunnelState::kFailed:
      return "failed";
  }
  return "unknown";
}

// The status of a profile with no tunnel: failed, nothing to retry.
SshTunnelStatus NoTunnelStatus() {
  SshTunnelStatus status;
  status.state = SshTunnelState::kFailed;
  return status;
}

// Watches the prefs that decide whether Koan's proxy is the effective one.
void WatchProxyPrefs(PrefChangeRegistrar& registrar,
                     const PrefService& prefs,
                     const base::RepeatingClosure& on_change) {
  registrar.Add(proxy_config::prefs::kProxy, on_change);
  registrar.Add(::prefs::kWebRTCIPHandlingPolicy, on_change);
  if (prefs.FindPreference(proxy_config::prefs::kProxyOverrideRules)) {
    registrar.Add(proxy_config::prefs::kProxyOverrideRules, on_change);
  }
}

}  // namespace

RemoteProfileStatus::RemoteProfileStatus() = default;
RemoteProfileStatus::RemoteProfileStatus(const RemoteProfileStatus&) = default;
RemoteProfileStatus& RemoteProfileStatus::operator=(
    const RemoteProfileStatus&) = default;
RemoteProfileStatus::~RemoteProfileStatus() = default;

bool RemoteProfileStatus::connected() const {
  return tunnel.state == SshTunnelState::kConnected && !overridden();
}

bool RemoteProfileStatus::overridden() const {
  return overridden_by != ProxyOverride::kNone;
}

RemoteProfileController::Params::Params() = default;
RemoteProfileController::Params::Params(Params&&) = default;
RemoteProfileController::Params& RemoteProfileController::Params::operator=(
    Params&&) = default;
RemoteProfileController::Params::~Params() = default;

RemoteProfileController::RemoteProfileController(Params params)
    : prefs_(*params.prefs),
      platform_(params.platform),
      prompts_(std::move(params.prompts)),
      reload_failed_tabs_(std::move(params.reload_failed_tabs)),
      remove_extension_control_(std::move(params.remove_extension_control)),
      extension_control_(std::move(params.extension_control)),
      command_line_(params.command_line
                        ? *params.command_line
                        : *base::CommandLine::ForCurrentProcess()),
      system_events_(params.system_events) {
  CHECK(prompts_);
  status_.available = platform_ != nullptr;
  registrar_.Init(&prefs_.get());
  registrar_.Add(kRemotePref,
                 base::BindRepeating(&RemoteProfileController::OnSettingChanged,
                                     base::Unretained(this)));
  WatchProxyPrefs(registrar_, prefs_.get(),
                  base::BindRepeating(&RemoteProfileController::Update,
                                      base::Unretained(this)));
  ResetTunnel();
  Update();
}

RemoteProfileController::~RemoteProfileController() {
  stop_timer_.Stop();
  restart_timer_.Stop();
  events_.reset();
  if (tunnel_) {
    tunnel_->RemoveObserver(this);
    // Stops ssh; its open prompts are cancelled through prompts_.
    tunnel_.reset();
  }
  registrar_.RemoveAll();
  otr_registrars_.clear();
  // At rest the prefs never name a live port.
  if (IsRemote(prefs_.get())) {
    WriteRemoteProxy(prefs_.get(), std::nullopt);
  } else {
    RestoreProxyPrefs(prefs_.get());
  }
}

base::CallbackListSubscription
RemoteProfileController::AddStatusChangedCallback(
    base::RepeatingClosure callback) {
  return status_callbacks_.Add(std::move(callback));
}

void RemoteProfileController::SetHasTabs(bool has_tabs) {
  has_tabs_ = has_tabs;
  if (!tunnel_) {
    return;
  }
  if (has_tabs) {
    stop_timer_.Stop();
    // A failed tunnel waits for the user's Reconnect (a changed host key, a
    // cancelled sign-in): it doesn't start again by itself.
    if (tunnel_->status().state == SshTunnelState::kStopped &&
        !status_.overridden() && !restart_timer_.IsRunning()) {
      tunnel_->Start();
    }
    return;
  }
  if (tunnel_->status().state != SshTunnelState::kStopped &&
      !stop_timer_.IsRunning()) {
    stop_timer_.Start(FROM_HERE, kStopAfterLastTab,
                      base::BindOnce(&RemoteProfileController::StopTunnel,
                                     weak_factory_.GetWeakPtr()));
  }
}

void RemoteProfileController::Reconnect() {
  if (!tunnel_ || status_.overridden()) {
    return;
  }
  restart_timer_.Stop();
  if (tunnel_->status().state == SshTunnelState::kStopped ||
      tunnel_->status().state == SshTunnelState::kFailed) {
    tunnel_->Start();
  } else {
    tunnel_->Reconnect();
  }
  // The old ssh is gone. Update() wrote DOWN already, unless this call came
  // from inside it (a status callback) and Update() runs again later: DOWN
  // now either way.
  WriteDownNow();
}

void RemoteProfileController::Recheck() {
  Update();
}

void RemoteProfileController::SetRemovedExtensionName(std::string_view id,
                                                      std::string_view name) {
  if (name.empty()) {
    return;
  }
  for (RemovedExtension& removed : status_.removed_extensions) {
    if (removed.id == id && removed.name.empty()) {
      removed.name = std::string(name);
      Notify();
      return;
    }
  }
}

void RemoteProfileController::AddOffTheRecordPrefs(PrefService* prefs) {
  CHECK(prefs);
  auto registrar = std::make_unique<PrefChangeRegistrar>();
  registrar->Init(prefs);
  WatchProxyPrefs(*registrar, *prefs,
                  base::BindRepeating(&RemoteProfileController::Update,
                                      base::Unretained(this)));
  otr_registrars_[prefs] = std::move(registrar);
  Update();
}

void RemoteProfileController::RemoveOffTheRecordPrefs(PrefService* prefs) {
  if (otr_registrars_.erase(prefs)) {
    Update();
  }
}

void RemoteProfileController::OnSshTunnelStatusChanged(
    const SshTunnelStatus& status) {
  Update();
}

void RemoteProfileController::OnSettingChanged() {
  // A profile that is no longer remote loses its controller (the owner
  // destroys it, and the destructor restores the prefs).
  if (!IsRemote(prefs_.get()) ||
      GetRemoteSshText(prefs_.get()) == status_.host) {
    return;
  }
  // A new host is a new tunnel. Until it is up the profile is DOWN, not on
  // the old tunnel's port, which another program could take once ssh is
  // gone. DOWN at once, also when this runs inside Update() (a status
  // callback changed the host) and Update() runs again later.
  ResetTunnel();
  WriteDownNow();
  Update();
  SetHasTabs(has_tabs_);
}

void RemoteProfileController::WriteDownNow() {
  WriteRemoteProxy(prefs_.get(), std::nullopt);
  status_.pref_port.reset();
}

void RemoteProfileController::ResetTunnel() {
  stop_timer_.Stop();
  restart_timer_.Stop();
  events_.reset();
  if (tunnel_) {
    tunnel_->RemoveObserver(this);
    // This may run inside the old tunnel's own notification (a status
    // callback changed the host), so it is not destroyed here: stopped now,
    // which ends ssh, and destroyed in a later task.
    tunnel_->Stop();
    retired_tunnels_.push_back(std::move(tunnel_));
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&RemoteProfileController::DestroyRetiredTunnels,
                       weak_factory_.GetWeakPtr()));
  }
  was_connected_ = false;
  status_.host = GetRemoteSshText(prefs_.get());
  std::optional<SshDestination> destination = ParseSshDestination(status_.host);
  status_.valid = destination.has_value();
  if (!destination || !platform_) {
    status_.tunnel = NoTunnelStatus();
    if (!destination) {
      LOG(WARNING) << "Remote profile: \"" << status_.host
                   << "\" isn't an ssh destination; the profile stays "
                      "disconnected";
    } else {
      LOG(WARNING) << "Remote profile: no SSH tunnels here (a Flatpak "
                      "without the ssh-auth socket); the profile stays "
                      "disconnected";
    }
    return;
  }
  status_.tunnel = SshTunnelStatus();
  tunnel_ = std::make_unique<SshTunnel>(std::move(*destination), platform_,
                                        prompts_.get());
  tunnel_->AddObserver(this);
  if (system_events_) {
    events_ = std::make_unique<SshTunnelSystemEvents>(tunnel_.get());
  }
}

void RemoteProfileController::Update() {
  if (updating_) {
    // Koan's own write, an extension's control going, or a status callback
    // acting on the controller: run again once this pass is done.
    update_again_ = true;
    return;
  }
  base::AutoReset<bool> updating(&updating_, true);
  int passes = 0;
  do {
    do {
      if (passes == kMaxUpdatePasses) {
        // Something keeps changing the state on every pass (a status
        // callback that always reconnects): stop here rather than spin on
        // the UI thread, with the profile DOWN. The next event runs Update()
        // again.
        LOG(ERROR) << "Remote profile " << status_.host << ": its state kept "
                   << "changing for " << kMaxUpdatePasses
                   << " passes; the tunnel is treated as down";
        WriteDownNow();
        was_connected_ = false;
        update_again_ = false;
        return;
      }
      ++passes;
      update_again_ = false;
      UpdateOnce();
    } while (update_again_);
    // A status callback may call Reconnect() or change the host; that sets
    // update_again_ and the prefs follow before Update() returns.
    Notify();
  } while (update_again_);
}

bool RemoteProfileController::AnyExtensionControl() const {
  if ((extension_control_ && extension_control_.Run()) ||
      ExtensionControlsRemotePrefs(prefs_.get())) {
    return true;
  }
  for (const auto& [otr_prefs, registrar] : otr_registrars_) {
    if (ExtensionControlsRemotePrefs(*otr_prefs)) {
      return true;
    }
  }
  return false;
}

void RemoteProfileController::RemoveExtensionControl() {
  if (!remove_extension_control_) {
    return;
  }
  std::vector<std::string> logged;
  for (RemovedExtension& removed : remove_extension_control_.Run()) {
    // One line per extension, also when it held several of the prefs.
    if (std::ranges::contains(logged, removed.id)) {
      continue;
    }
    logged.push_back(removed.id);
    // No name yet: the id alone (SetRemovedExtensionName() adds it later).
    LOG(WARNING) << "Remote profile " << status_.host << ": removed extension "
                 << (removed.name.empty()
                         ? removed.id
                         : removed.name + " (" + removed.id + ")")
                 << "'s control of its proxy or WebRTC policy";
    if (!std::ranges::contains(status_.removed_extensions, removed.id,
                               &RemovedExtension::id)) {
      status_.removed_extensions.push_back(std::move(removed));
    }
  }
}

void RemoteProfileController::StartTunnel() {
  if (!tunnel_ || status_.overridden() || !has_tabs_ ||
      restart_timer_.IsRunning()) {
    return;
  }
  if (tunnel_->status().state == SshTunnelState::kStopped) {
    tunnel_->Start();
  }
}

void RemoteProfileController::RestartAfterOverride() {
  // A failed tunnel keeps its failure (a changed host key, a cancelled
  // sign-in) until the user's Reconnect().
  if (!tunnel_ || tunnel_->status().state != SshTunnelState::kStopped) {
    return;
  }
  const base::TimeTicks now = base::TimeTicks::Now();
  if (!last_override_restart_.is_null() &&
      now - last_override_restart_ < SshTunnel::kStableConnection) {
    ++override_restarts_;
  } else {
    override_restarts_ = 0;
  }
  // The tunnel's own backoff: none the first time, then 1 s, doubling, at
  // most a minute.
  base::TimeDelta delay;
  if (override_restarts_ > 0) {
    delay = SshTunnel::kFirstRetryDelay;
    for (int i = 1; i < override_restarts_ && delay < SshTunnel::kMaxRetryDelay;
         ++i) {
      delay *= 2;
    }
    delay = std::min(delay, SshTunnel::kMaxRetryDelay);
  }
  last_override_restart_ = now + delay;
  if (delay.is_zero()) {
    // Starts the tunnel if the profile has a tab; a nested Update().
    StartTunnel();
    return;
  }
  restart_timer_.Start(FROM_HERE, delay,
                       base::BindOnce(&RemoteProfileController::StartTunnel,
                                      weak_factory_.GetWeakPtr()));
}

void RemoteProfileController::UpdateOnce() {
  const SshTunnelState old_state = status_.tunnel.state;

  // Fail closed against extensions (decision 2): their control of the prefs
  // goes, or the tunnel doesn't run.
  if (AnyExtensionControl()) {
    RemoveExtensionControl();
  }
  const bool blocked = AnyExtensionControl();
  if (blocked != status_.blocked_by_extension) {
    status_.blocked_by_extension = blocked;
    if (blocked) {
      LOG(ERROR) << "Remote profile " << status_.host
                 << ": an extension holds a value of its proxy or WebRTC "
                    "policy and Koan could not remove it; the profile stays "
                    "DOWN and the tunnel stays off until it is gone";
    } else {
      VLOG(1) << "Remote profile " << status_.host
              << ": no extension controls its proxy or WebRTC policy now";
    }
  }

  // Who else holds the profile's proxy (rule 5). Only a store above the
  // user's, a proxy switch or override rules count, so Koan's own value in
  // the user store doesn't change the answer.
  ProxyOverride overridden_by =
      FindProxyOverride(prefs_.get(), command_line_.get());
  for (const auto& [otr_prefs, registrar] : otr_registrars_) {
    if (overridden_by != ProxyOverride::kNone) {
      break;
    }
    overridden_by = FindProxyOverride(*otr_prefs, command_line_.get());
  }
  // An extension's value that no pref shows (Koan's extension pref store
  // hides it) or that equals Koan's own: no override of the traffic, but the
  // extension's control still keeps the tunnel off. The error above said so.
  bool held_only = false;
  if (status_.blocked_by_extension && overridden_by == ProxyOverride::kNone) {
    overridden_by = ProxyOverride::kExtension;
    held_only = true;
  }
  const bool was_overridden = status_.overridden();
  if (overridden_by != status_.overridden_by) {
    if (overridden_by != ProxyOverride::kNone && !held_only) {
      LOG(WARNING) << "Remote profile " << status_.host
                   << ": its proxy is overridden by "
                   << ProxyOverrideName(overridden_by)
                   << "; its traffic may not go through a tunnel, so none "
                      "is run while it is";
    } else if (overridden_by == ProxyOverride::kNone) {
      VLOG(1) << "Remote profile " << status_.host
              << ": its proxy is no longer overridden";
    }
  }
  status_.overridden_by = overridden_by;

  // Overridden: nothing would use the tunnel, so it doesn't run, and the
  // profile is never connected. It runs again when the override goes.
  // A failed tunnel isn't stopped: it keeps its failure for the user.
  if (status_.overridden() && !was_overridden) {
    stop_timer_.Stop();
    restart_timer_.Stop();
    if (tunnel_ && tunnel_->status().state != SshTunnelState::kFailed) {
      // Notifies at once; the nested Update() runs after this pass.
      tunnel_->Stop();
    }
  } else if (!status_.overridden() && was_overridden) {
    RestartAfterOverride();
  }
  if (tunnel_) {
    status_.tunnel = tunnel_->status();
  }

  // Fail closed: any state but connected, and any override, is DOWN.
  std::optional<uint16_t> live_port;
  if (tunnel_ && !status_.overridden() &&
      status_.tunnel.state == SshTunnelState::kConnected &&
      status_.tunnel.port != 0) {
    live_port = status_.tunnel.port;
  }
  WriteRemoteProxy(prefs_.get(), live_port);
  status_.pref_port = live_port;

  if (status_.tunnel.state != old_state) {
    if (status_.tunnel.state == SshTunnelState::kFailed ||
        status_.tunnel.state == SshTunnelState::kRetrying) {
      LOG(WARNING) << "Remote profile " << status_.host << ": "
                   << StateName(status_.tunnel.state) << " ("
                   << static_cast<int>(status_.tunnel.failure) << ") "
                   << status_.tunnel.detail;
    } else {
      VLOG(1) << "Remote profile " << status_.host << ": "
              << StateName(status_.tunnel.state);
    }
  }

  // Tabs that failed while the profile wasn't connected load now. Never
  // while overridden: they could load directly (and no tunnel runs then).
  const bool connected = status_.connected();
  if (connected && !was_connected_ && reload_failed_tabs_) {
    // Posted: after the profile's network contexts took the new port.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, reload_failed_tabs_);
  }
  was_connected_ = connected;
}

void RemoteProfileController::DestroyRetiredTunnels() {
  retired_tunnels_.clear();
}

void RemoteProfileController::StopTunnel() {
  if (tunnel_) {
    tunnel_->Stop();
  }
}

void RemoteProfileController::Notify() {
  status_callbacks_.Notify();
}

CancellingSshPromptDelegate::CancellingSshPromptDelegate() = default;
CancellingSshPromptDelegate::~CancellingSshPromptDelegate() = default;

void CancellingSshPromptDelegate::ShowSshPrompt(int id,
                                                std::string_view destination,
                                                const SshPrompt& prompt,
                                                SshPromptReplyCallback reply) {
  if (!reply) {
    return;  // A notice has no answer.
  }
  LOG(WARNING) << "Remote profile " << destination
               << ": ssh asked a question and Koan has no prompt UI yet "
                  "(#445 slice 2); cancelled. Use a key in your ssh agent "
                  "and a known host key.";
  // A cancelled secret makes the tunnel kill ssh, so ssh never sends an
  // empty answer; a question gets "no". Posted: never inside the tunnel's
  // own call.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(std::move(reply), prompt.kind == SshPromptKind::kSecret
                                           ? SshPromptReply::Cancel()
                                           : SshPromptReply::No()));
}

void CancellingSshPromptDelegate::CancelSshPrompt(int id) {}

}  // namespace koan::remote
